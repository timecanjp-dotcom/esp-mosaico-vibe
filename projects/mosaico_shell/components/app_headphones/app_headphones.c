#include "app_headphones.h"

#include <stdio.h>
#include <string.h>
#include "esp_a2dp_api.h"
#include "esp_a2dp_legacy_api.h"
#include "esp_avrc_api.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

enum {
    SERVICE = 0x4d41, METHOD = 6, ADDRESS_LEN = APP_HEADPHONES_ADDRESS_BYTES,
    PCM_BUFFER_BYTES = 8192, PCM_WRITE_TIMEOUT_MS = 200, DISCOVERY_UNITS = 8,
    PCM_BATCH_SAMPLES = 48, START_WAIT_MS = 1500, WAIT_STEP_MS = 20,
    AVRC_VOLUME_MAX = 127, AVRC_MAX_LABEL = 15, AVRC_CAPS_LABEL = 0, VOLUME_UNSET = 101,
};

enum { START = 1, SCAN, CONNECT, DISCONNECT };

static const char *TAG = "headphones";
static const char *const STORAGE_NAMESPACE = "bt_headphones";
static const char *const STORAGE_KEY = "devices_v1";

/* Single Classic stack, one selected peer and one playback worker at a time.
 * The control interface selects the peer; the BT task owns protocol callbacks. */
static struct {
    portMUX_TYPE lock;
    bool start_attempted, ready, searched, streaming, want_stream, suspend_pending;
    app_headphones_state_t connection;
    esp_err_t error;
    unsigned output_rate, output_channels, stream_id;
    uint8_t peer[ADDRESS_LEN];
    unsigned count;
    app_headphones_device_t discovered[APP_HEADPHONES_MAX_RESULTS];
    unsigned saved_count;
    bool saved_dirty;
    app_headphones_device_t saved[APP_HEADPHONES_MAX_RESULTS];
    bool avrc_connected, avrc_volume_ready, avrc_ack;
    uint8_t avrc_requested, avrc_label;
    StreamBufferHandle_t pcm;
} service = { .lock = portMUX_INITIALIZER_UNLOCKED, .avrc_requested = VOLUME_UNSET };

static unsigned find_device(const app_headphones_device_t *list, unsigned count, const uint8_t *address)
{
    unsigned index = 0;
    while (index < count && memcmp(list[index].address, address, ADDRESS_LEN)) ++index;
    return index;
}

/* Called only with the service lock. The newest connection fits even when the list is full. */
static void remember_peer(void)
{
    unsigned index = find_device(service.saved, service.saved_count, service.peer);
    unsigned current = find_device(service.discovered, service.count, service.peer);
    if (index == service.saved_count) {
        if (service.saved_count < APP_HEADPHONES_MAX_RESULTS) ++service.saved_count;
        else --index;
        service.saved[index] = (app_headphones_device_t){0};
        memcpy(service.saved[index].address, service.peer, ADDRESS_LEN);
        service.saved_dirty = true;
    }
    if (current < service.count && service.discovered[current].name[0] &&
            strcmp(service.saved[index].name, service.discovered[current].name)) {
        memcpy(service.saved[index].name, service.discovered[current].name, sizeof(service.saved[index].name));
        service.saved_dirty = true;
    }
}

void app_headphones_flush_devices(void)
{
    app_headphones_device_t devices[APP_HEADPHONES_MAX_RESULTS];
    unsigned count = 0;
    portENTER_CRITICAL(&service.lock);
    if (service.saved_dirty) {
        service.saved_dirty = false;
        count = service.saved_count;
        memcpy(devices, service.saved, count * sizeof(*devices));
    }
    portEXIT_CRITICAL(&service.lock);
    if (!count) return;

    nvs_handle_t nvs;
    esp_err_t result = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &nvs);
    if (result == ESP_OK) {
        result = nvs_set_blob(nvs, STORAGE_KEY, devices, count * sizeof(*devices));
        if (result == ESP_OK) result = nvs_commit(nvs);
        nvs_close(nvs);
    }
    if (result != ESP_OK) ESP_LOGW(TAG, "Could not save headphones: %s", esp_err_to_name(result));
}

static void restore_devices(void)
{
    app_headphones_device_t devices[APP_HEADPHONES_MAX_RESULTS] = {0};
    unsigned count = 0;
    nvs_handle_t nvs;
    if (nvs_open(STORAGE_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK) {
        size_t size = sizeof(devices);
        if (nvs_get_blob(nvs, STORAGE_KEY, devices, &size) == ESP_OK && size <= sizeof(devices) &&
                size % sizeof(*devices) == 0) count = size / sizeof(*devices);
        nvs_close(nvs);
    }
    /* Import Classic link keys written by older versions, which lacked a device list. */
    esp_bd_addr_t bonded[APP_HEADPHONES_MAX_RESULTS];
    int bonded_count = APP_HEADPHONES_MAX_RESULTS;
    if (esp_bt_gap_get_bond_device_list(&bonded_count, bonded) == ESP_OK) {
        for (int i = 0; i < bonded_count && count < APP_HEADPHONES_MAX_RESULTS; ++i) {
            if (find_device(devices, count, bonded[i]) != count) continue;
            devices[count] = (app_headphones_device_t){0};
            memcpy(devices[count++].address, bonded[i], ADDRESS_LEN);
        }
    }
    for (unsigned i = 0; i < count; ++i) devices[i].name[sizeof(devices[i].name) - 1] = '\0';
    portENTER_CRITICAL(&service.lock);
    memcpy(service.saved, devices, count * sizeof(*devices));
    memcpy(service.discovered, devices, count * sizeof(*devices));
    service.saved_count = service.count = count;
    portEXIT_CRITICAL(&service.lock);
}

static void fail(esp_err_t error)
{
    portENTER_CRITICAL(&service.lock);
    service.error = error;
    portEXIT_CRITICAL(&service.lock);
}

static bool selected_peer(const uint8_t address[ADDRESS_LEN])
{
    portENTER_CRITICAL(&service.lock);
    bool selected = service.connection >= APP_HEADPHONES_CONNECTING && !memcmp(service.peer, address, ADDRESS_LEN);
    portEXIT_CRITICAL(&service.lock);
    return selected;
}

static void avrc_event(esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t *data)
{
    if (event == ESP_AVRC_CT_CONNECTION_STATE_EVT) {
        if (!selected_peer(data->conn_stat.remote_bda)) return;
        portENTER_CRITICAL(&service.lock);
        service.avrc_connected = data->conn_stat.connected;
        service.avrc_requested = VOLUME_UNSET;
        service.avrc_ack = false;
        service.avrc_volume_ready = false;
        portEXIT_CRITICAL(&service.lock);
        if (data->conn_stat.connected) (void)esp_avrc_ct_send_get_rn_capabilities_cmd(AVRC_CAPS_LABEL);
    } else if (event == ESP_AVRC_CT_GET_RN_CAPABILITIES_RSP_EVT) {
        bool has_volume = esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_TEST,
                            &data->get_rn_caps_rsp.evt_set, ESP_AVRC_RN_VOLUME_CHANGE);
        portENTER_CRITICAL(&service.lock);
        service.avrc_volume_ready = service.avrc_connected && has_volume;
        portEXIT_CRITICAL(&service.lock);
    } else if (event == ESP_AVRC_CT_SET_ABSOLUTE_VOLUME_RSP_EVT) {
        portENTER_CRITICAL(&service.lock);
        uint8_t target = (uint8_t)((service.avrc_requested * AVRC_VOLUME_MAX + 50u) / 100u);
        service.avrc_ack = service.avrc_connected && service.avrc_requested != VOLUME_UNSET &&
                           data->set_volume_rsp.volume == target;
        portEXIT_CRITICAL(&service.lock);
    }
}

static unsigned pcm_volume(unsigned requested)
{
    bool send = false;
    uint8_t label = 0;
    portENTER_CRITICAL(&service.lock);
    if (service.avrc_connected && service.avrc_volume_ready && service.avrc_requested != requested) {
        send = true;
        service.avrc_requested = (uint8_t)requested;
        service.avrc_ack = false;
        service.avrc_label = service.avrc_label >= AVRC_MAX_LABEL ? 1 : service.avrc_label + 1;
        label = service.avrc_label;
    }
    bool applied = service.avrc_ack && service.avrc_requested == requested;
    portEXIT_CRITICAL(&service.lock);
    if (send) {
        uint8_t absolute = (uint8_t)((requested * AVRC_VOLUME_MAX + 50u) / 100u);
        esp_err_t result = esp_avrc_ct_send_set_absolute_volume_cmd(label, absolute);
        if (result != ESP_OK) ESP_LOGW(TAG, "AVRCP volume not accepted: %s", esp_err_to_name(result));
    }
    return applied && requested ? 100 : requested;
}

static void gap_event(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *data)
{
    if (event == ESP_BT_GAP_CFM_REQ_EVT) {
        (void)esp_bt_gap_ssp_confirm_reply(data->cfm_req.bda, selected_peer(data->cfm_req.bda));
        return;
    }
    if (event == ESP_BT_GAP_DISC_STATE_CHANGED_EVT && data->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED) {
        portENTER_CRITICAL(&service.lock);
        if (service.connection == APP_HEADPHONES_SCANNING) service.connection = APP_HEADPHONES_IDLE;
        portEXIT_CRITICAL(&service.lock);
        return;
    }
    if (event != ESP_BT_GAP_DISC_RES_EVT) return;
    uint32_t cod = 0;
    uint8_t *name = NULL, name_len = 0;
    for (int i = 0; i < data->disc_res.num_prop; ++i) {
        const esp_bt_gap_dev_prop_t *prop = &data->disc_res.prop[i];
        if (prop->type == ESP_BT_GAP_DEV_PROP_COD && prop->len == sizeof(cod))
            memcpy(&cod, prop->val, sizeof(cod));
        else if (prop->type == ESP_BT_GAP_DEV_PROP_BDNAME && prop->len > 0) {
            name = prop->val;
            name_len = prop->len > 31 ? 31 : prop->len;
        } else if (prop->type == ESP_BT_GAP_DEV_PROP_EIR && prop->len == ESP_BT_GAP_EIR_DATA_LEN && !name) {
            name = esp_bt_gap_resolve_eir_data(prop->val, ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME, &name_len);
        }
    }
    portENTER_CRITICAL(&service.lock);
    if (service.connection == APP_HEADPHONES_SCANNING) {
        unsigned index = find_device(service.discovered, service.count, data->disc_res.bda);
        bool likely_audio = esp_bt_gap_get_cod_major_dev(cod) == ESP_BT_COD_MAJOR_DEV_AV ||
                            (esp_bt_gap_get_cod_srvc(cod) & ESP_BT_COD_SRVC_RENDERING);
        if (index < service.count || (likely_audio && service.count < APP_HEADPHONES_MAX_RESULTS)) {
            app_headphones_device_t *result = &service.discovered[index];
            if (index == service.count) {
                ++service.count;
                memcpy(result->address, data->disc_res.bda, ADDRESS_LEN);
                result->name[0] = '\0';
            }
            if (name) {
                unsigned len = name_len < sizeof(result->name) ? name_len : sizeof(result->name) - 1;
                for (unsigned i = 0; i < len; ++i) {
                    unsigned char c = name[i];
                    result->name[i] = (c >= 32 && c < 127) ? c : '?';
                }
                result->name[len] = '\0';
            }
        }
    }
    portEXIT_CRITICAL(&service.lock);
}

static void source_event(esp_a2d_cb_event_t event, esp_a2d_cb_param_t *data)
{
    if (event == ESP_A2D_PROF_STATE_EVT) {
        portENTER_CRITICAL(&service.lock);
        service.ready = data->a2d_prof_stat.init_state == ESP_A2D_INIT_SUCCESS;
        if (!service.ready) service.error = ESP_FAIL;
        portEXIT_CRITICAL(&service.lock);
        return;
    }
    if (event == ESP_A2D_CONNECTION_STATE_EVT && selected_peer(data->conn_stat.remote_bda)) {
        if (data->conn_stat.state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
            portENTER_CRITICAL(&service.lock);
            if (service.connection == APP_HEADPHONES_CONNECTING) {
                service.connection = APP_HEADPHONES_CONNECTED;
                remember_peer();
            }
            portEXIT_CRITICAL(&service.lock);
        } else if (data->conn_stat.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
            portENTER_CRITICAL(&service.lock);
            if (service.connection == APP_HEADPHONES_CONNECTING) service.error = ESP_ERR_NOT_FOUND;
            service.connection = APP_HEADPHONES_IDLE;
            service.streaming = service.want_stream = service.suspend_pending = false;
            service.avrc_connected = service.avrc_volume_ready = service.avrc_ack = false;
            service.avrc_requested = VOLUME_UNSET;
            service.output_rate = service.output_channels = 0;
            portEXIT_CRITICAL(&service.lock);
        }
    } else if (event == ESP_A2D_AUDIO_CFG_EVT && selected_peer(data->audio_cfg.remote_bda)
               && data->audio_cfg.mcc.type == ESP_A2D_MCT_SBC) {
        const esp_a2d_cie_sbc_t *sbc = &data->audio_cfg.mcc.cie.sbc_info;
        unsigned rate = 0;
        switch (sbc->samp_freq) {
        case ESP_A2D_SBC_CIE_SF_16K: rate = 16000; break;
        case ESP_A2D_SBC_CIE_SF_32K: rate = 32000; break;
        case ESP_A2D_SBC_CIE_SF_44K: rate = 44100; break;
        case ESP_A2D_SBC_CIE_SF_48K: rate = 48000; break;
        }
        portENTER_CRITICAL(&service.lock);
        service.output_rate = rate;
        service.output_channels = sbc->ch_mode == ESP_A2D_SBC_CIE_CH_MODE_MONO ? 1 : 2;
        portEXIT_CRITICAL(&service.lock);
    } else if (event == ESP_A2D_MEDIA_CTRL_ACK_EVT) {
        bool success = data->media_ctrl_stat.status == ESP_A2D_MEDIA_CTRL_ACK_SUCCESS;
        portENTER_CRITICAL(&service.lock);
        bool want_stream = service.want_stream;
        if (data->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_SUSPEND) service.suspend_pending = false;
        if (!success && want_stream) service.error = ESP_FAIL;
        portEXIT_CRITICAL(&service.lock);
        if (success && want_stream && data->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY) {
            esp_err_t result = esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_START);
            if (result != ESP_OK) fail(result);
        }
    } else if (event == ESP_A2D_AUDIO_STATE_EVT && selected_peer(data->audio_stat.remote_bda)) {
        portENTER_CRITICAL(&service.lock);
        bool streaming = data->audio_stat.state == ESP_A2D_AUDIO_STATE_STARTED;
        if (streaming != service.streaming) ++service.stream_id;
        service.streaming = streaming;
        bool unexpected = streaming && !service.want_stream;
        portEXIT_CRITICAL(&service.lock);
        if (unexpected) (void)esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_SUSPEND);
    }
}

static int32_t read_pcm(uint8_t *data, int32_t len)
{
    if (!data || len <= 0) return 0;
    size_t read = xStreamBufferReceive(service.pcm, data, (size_t)len, 0);
    memset(data + read, 0, (size_t)len - read);
    return len;
}

static esp_err_t start(void)
{
    /* The resident BLE camera shutter initializes the shared dual-mode host. */
    esp_err_t result = esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED
                         ? ESP_OK : ESP_ERR_INVALID_STATE;
    if (result != ESP_OK) return result;
    restore_devices();
    service.pcm = xStreamBufferCreate(PCM_BUFFER_BYTES, 1);
    if (!service.pcm) return ESP_ERR_NO_MEM;
    if (result == ESP_OK) result = esp_bt_gap_register_callback(gap_event);
    if (result == ESP_OK) result = esp_bt_gap_set_scan_mode(ESP_BT_NON_CONNECTABLE, ESP_BT_NON_DISCOVERABLE);
    if (result == ESP_OK) {
        esp_err_t avrc = esp_avrc_ct_register_callback(avrc_event);
        if (avrc == ESP_OK) avrc = esp_avrc_ct_init();
        if (avrc != ESP_OK) ESP_LOGW(TAG, "AVRCP unavailable: %s", esp_err_to_name(avrc));
    }
    if (result == ESP_OK) result = esp_a2d_register_callback(source_event);
    if (result == ESP_OK) result = esp_a2d_source_register_data_callback(read_pcm);
    if (result == ESP_OK) result = esp_a2d_source_init();
    return result;
}

esp_err_t app_headphones_open(app_headphones_pcm_t *pcm)
{
    portENTER_CRITICAL(&service.lock);
    app_headphones_state_t connection = service.connection;
    portEXIT_CRITICAL(&service.lock);
    if (connection == APP_HEADPHONES_IDLE || connection == APP_HEADPHONES_SCANNING) return ESP_ERR_NOT_FOUND;
    if (connection != APP_HEADPHONES_CONNECTED) return ESP_ERR_INVALID_STATE;

    /* Finish the prior stream's asynchronous suspend before restarting it. */
    for (unsigned elapsed = 0; elapsed < START_WAIT_MS; elapsed += WAIT_STEP_MS) {
        portENTER_CRITICAL(&service.lock);
        bool suspending = service.suspend_pending;
        portEXIT_CRITICAL(&service.lock);
        if (!suspending) break;
        vTaskDelay(pdMS_TO_TICKS(WAIT_STEP_MS) + 1);
    }
    portENTER_CRITICAL(&service.lock);
    bool start = service.connection == APP_HEADPHONES_CONNECTED && !service.suspend_pending;
    bool streaming = service.streaming;
    if (start) {
        service.want_stream = true;
        service.error = ESP_OK;
    }
    portEXIT_CRITICAL(&service.lock);
    if (!start) return ESP_ERR_INVALID_STATE;

    (void)xStreamBufferReset(service.pcm);
    esp_err_t result = streaming ? ESP_OK : esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY);
    for (unsigned elapsed = 0; result == ESP_OK && elapsed < START_WAIT_MS; elapsed += WAIT_STEP_MS) {
        portENTER_CRITICAL(&service.lock);
        bool ready = service.streaming && service.output_rate != 0;
        *pcm = (app_headphones_pcm_t){
            .output_rate = service.output_rate, .output_channels = service.output_channels,
            .stream_id = service.stream_id,
        };
        result = service.connection == APP_HEADPHONES_CONNECTED ? service.error : ESP_ERR_INVALID_STATE;
        portEXIT_CRITICAL(&service.lock);
        if (ready && result == ESP_OK) return ESP_OK;
        if (result == ESP_OK) vTaskDelay(pdMS_TO_TICKS(WAIT_STEP_MS) + 1);
    }
    app_headphones_close(false);
    return result == ESP_OK ? ESP_ERR_TIMEOUT : result;
}

static bool same_stream(const app_headphones_pcm_t *pcm)
{
    portENTER_CRITICAL(&service.lock);
    bool available = service.connection == APP_HEADPHONES_CONNECTED && service.streaming && pcm->stream_id == service.stream_id &&
                     pcm->output_rate == service.output_rate && pcm->output_channels == service.output_channels;
    portEXIT_CRITICAL(&service.lock);
    return available;
}

static esp_err_t write_batch(const int16_t *samples, size_t count)
{
    size_t bytes = count * sizeof(*samples);
    const uint8_t *cursor = (const uint8_t *)samples;
    while (bytes) {
        size_t sent = xStreamBufferSend(service.pcm, cursor, bytes, pdMS_TO_TICKS(PCM_WRITE_TIMEOUT_MS));
        if (!sent) return ESP_ERR_TIMEOUT;
        bytes -= sent;
        cursor += sent;
    }
    return ESP_OK;
}

esp_err_t app_headphones_write(app_headphones_pcm_t *pcm, const void *data, size_t bytes,
                             unsigned rate, unsigned channels, unsigned volume)
{
    if (!data || (channels != 1 && channels != 2) || rate < 8000 || rate > 48000 ||
        volume > 100 || bytes % (sizeof(int16_t) * channels)) return ESP_ERR_INVALID_ARG;
    if (!same_stream(pcm)) return ESP_ERR_INVALID_STATE;
    volume = pcm_volume(volume);
    if (pcm->input_rate != rate) {
        pcm->input_rate = rate;
        pcm->phase = 0;
    }
    const uint8_t *input = data;
    int16_t batch[PCM_BATCH_SAMPLES];
    unsigned used = 0;
    for (size_t i = 0; i < bytes; i += channels * sizeof(int16_t)) {
        int16_t left, right;
        memcpy(&left, input + i, sizeof(left));
        right = left;
        if (channels == 2) memcpy(&right, input + i + sizeof(left), sizeof(right));
        pcm->phase += pcm->output_rate;
        while (pcm->phase >= rate) {
            pcm->phase -= rate;
            if (pcm->output_channels == 1) {
                batch[used++] = ((int)left + right) * (int)volume / 200;
            } else {
                batch[used++] = (int)left * (int)volume / 100;
                batch[used++] = (int)right * (int)volume / 100;
            }
            if (used == PCM_BATCH_SAMPLES) {
                esp_err_t result = write_batch(batch, used);
                if (result != ESP_OK) return result;
                used = 0;
            }
        }
    }
    return used ? write_batch(batch, used) : ESP_OK;
}

unsigned app_headphones_buffer_ms(const app_headphones_pcm_t *pcm)
{
    unsigned bytes_per_second = pcm->output_rate * pcm->output_channels * sizeof(int16_t);
    return (PCM_BUFFER_BYTES * 1000u + bytes_per_second - 1) / bytes_per_second;
}

void app_headphones_close(bool drain)
{
    if (drain) {
        for (unsigned i = 0; i < 30 && !xStreamBufferIsEmpty(service.pcm); ++i)
            vTaskDelay(pdMS_TO_TICKS(10) + 1);
    }
    (void)xStreamBufferReset(service.pcm);
    portENTER_CRITICAL(&service.lock);
    service.want_stream = false;
    bool suspend = service.connection == APP_HEADPHONES_CONNECTED && service.streaming && !service.suspend_pending;
    if (suspend) service.suspend_pending = true;
    portEXIT_CRITICAL(&service.lock);
    if (suspend && esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_SUSPEND) != ESP_OK) {
        portENTER_CRITICAL(&service.lock);
        service.suspend_pending = false;
        portEXIT_CRITICAL(&service.lock);
    }
}

/* Commands are binary: 0 status, 1 start, 2 scan, 3 + six MAC bytes connect,
 * 4 disconnect. Status is a text header followed by one MAC/name per line. */
static esp_err_t status(uint8_t *response, size_t capacity, size_t *length)
{
    portENTER_CRITICAL(&service.lock);
    bool ready = service.ready, streaming = service.streaming;
    unsigned count = service.count, rate = service.output_rate, channels = service.output_channels;
    int state = service.connection, error = service.error;
    portEXIT_CRITICAL(&service.lock);
    int written = snprintf((char *)response, capacity, "ready=%d state=%d audio=%d rate=%u channels=%u error=%d\n",
                           ready, state, streaming, rate, channels, error);
    if (written < 0 || (size_t)written >= capacity) return ESP_ERR_INVALID_SIZE;
    size_t used = (size_t)written;
    for (unsigned i = 0; i < count; ++i) {
        portENTER_CRITICAL(&service.lock);
        app_headphones_device_t entry = service.discovered[i];
        portEXIT_CRITICAL(&service.lock);
        const uint8_t *mac = entry.address;
        written = snprintf((char *)response + used, capacity - used,
                           "%02X:%02X:%02X:%02X:%02X:%02X %s\n",
                           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], entry.name);
        if (written < 0 || (size_t)written >= capacity - used) return ESP_ERR_INVALID_SIZE;
        used += (size_t)written;
    }
    *length = used;
    return ESP_OK;
}

static esp_err_t command_run(uint8_t command, const uint8_t *address, bool require_discovery)
{
    app_headphones_state_t next = APP_HEADPHONES_IDLE, previous;
    uint8_t peer[ADDRESS_LEN] = {0};
    portENTER_CRITICAL(&service.lock);
    previous = service.connection;
    bool allowed = false;
    if (command == START) {
        if (service.start_attempted) {
            esp_err_t error = service.ready ? ESP_OK : service.error;
            portEXIT_CRITICAL(&service.lock);
            return error;
        }
        service.start_attempted = true;
        allowed = true;
    } else if (service.ready && previous == APP_HEADPHONES_IDLE && command == SCAN) {
        next = APP_HEADPHONES_SCANNING;
        service.count = service.saved_count;
        memcpy(service.discovered, service.saved, service.count * sizeof(*service.saved));
        service.searched = true;
        allowed = true;
    } else if (service.ready && previous == APP_HEADPHONES_IDLE && command == CONNECT) {
        allowed = !require_discovery;
        for (unsigned i = 0; !allowed && i < service.count; ++i)
            allowed = !memcmp(address, service.discovered[i].address, ADDRESS_LEN);
        if (allowed) {
            next = APP_HEADPHONES_CONNECTING;
            memcpy(peer, address, ADDRESS_LEN);
            memcpy(service.peer, peer, ADDRESS_LEN);
        }
    } else if (service.ready && previous == APP_HEADPHONES_CONNECTED && command == DISCONNECT) {
        next = APP_HEADPHONES_DISCONNECTING;
        memcpy(peer, service.peer, ADDRESS_LEN);
        allowed = true;
    }
    if (allowed) {
        service.connection = next;
        service.error = ESP_OK;
    }
    portEXIT_CRITICAL(&service.lock);
    if (!allowed) return ESP_ERR_INVALID_STATE;
    esp_err_t result;
    switch (command) {
    case START: result = start(); break;
    case SCAN: result = esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, DISCOVERY_UNITS, 0); break;
    case CONNECT: result = esp_a2d_source_connect(peer); break;
    default: result = esp_a2d_source_disconnect(peer); break;
    }
    portENTER_CRITICAL(&service.lock);
    if (result != ESP_OK && service.connection == next) {
        service.error = result;
        service.connection = previous;
    }
    portEXIT_CRITICAL(&service.lock);
    if (result != ESP_OK) ESP_LOGW(TAG, "Command %u failed: %s", command, esp_err_to_name(result));
    return result;
}

void app_headphones_snapshot(app_headphones_snapshot_t *out)
{
    portENTER_CRITICAL(&service.lock);
    out->available = true;
    out->ready = service.ready;
    out->searched = service.searched;
    out->state = service.connection;
    out->error = service.error;
    out->count = service.count;
    out->saved_count = service.saved_count;
    memcpy(out->peer, service.peer, sizeof(out->peer));
    memcpy(out->devices, service.discovered, sizeof(out->devices));
    portEXIT_CRITICAL(&service.lock);
}

esp_err_t app_headphones_start(void) { return command_run(START, NULL, false); }
esp_err_t app_headphones_scan(void) { return command_run(SCAN, NULL, false); }
esp_err_t app_headphones_disconnect(void) { return command_run(DISCONNECT, NULL, false); }
bool app_headphones_connected(void)
{
    portENTER_CRITICAL(&service.lock);
    bool connected = service.connection == APP_HEADPHONES_CONNECTED;
    portEXIT_CRITICAL(&service.lock);
    return connected;
}

esp_err_t app_headphones_connect(const char *address)
{
    uint8_t peer[ADDRESS_LEN];
    if (strlen(address) != sizeof(peer) * 2) return ESP_ERR_INVALID_ARG;
    for (unsigned i = 0; i < sizeof(peer); ++i) {
        unsigned value = 0;
        for (unsigned digit = 0; digit < 2; ++digit) {
            char ch = *address++;
            if (ch >= '0' && ch <= '9') value = value * 16 + (unsigned)(ch - '0');
            else if (ch >= 'A' && ch <= 'F') value = value * 16 + (unsigned)(ch - 'A' + 10);
            else return ESP_ERR_INVALID_ARG;
        }
        peer[i] = (uint8_t)value;
    }
    return command_run(CONNECT, peer, true);
}

static esp_err_t control(const esp_iris_rpc_request_t *request, uint8_t *response,
                         size_t capacity, size_t *length, void *context)
{
    (void)context;
    if (!request->payload_size) return ESP_ERR_INVALID_ARG;
    uint8_t command = request->payload[0];
    if (request->payload_size != (command == CONNECT ? 1 + ADDRESS_LEN : 1)) return ESP_ERR_INVALID_SIZE;
    if (command == 0) return status(response, capacity, length);
    return command_run(command, request->payload + 1, false);
}

esp_err_t app_headphones_register(void)
{
    return esp_iris_rpc_register(SERVICE, METHOD, control, NULL);
}
