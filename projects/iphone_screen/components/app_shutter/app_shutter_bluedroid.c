/* BLE HID camera shutter for the dual-mode Bluedroid development profile. */
#include "app_shutter.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_ble_api.h"
#include "esp_gatts_api.h"
#include "esp_hidd.h"
#include "esp_hidd_gatts.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

#define SHUTTER_NAME "Mosaico-Shutter"
static const char *TAG = "shutter";
enum { REPORT_ID = 1, PRESS_MS = 80, BONDS_SHOWN = 3 };
static const uint8_t report_map[] = {
    0x05,0x0c, 0x09,0x01, 0xa1,0x01, 0x85,REPORT_ID,
    0x09,0xe9, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x01,
    0x81,0x02, 0x75,0x07, 0x95,0x01, 0x81,0x03, 0xc0
};
static esp_hid_raw_report_map_t maps[] = {
    { .data = report_map, .len = sizeof(report_map) },
};
static const esp_hid_device_config_t hid_config = {
    .vendor_id = 0xffff, .product_id = 1, .version = 0x0100,
    .device_name = SHUTTER_NAME, .manufacturer_name = "Mosaico prototype",
    .serial_number = "", .report_maps = maps, .report_maps_len = 1,
};
#define SETUP_SERVICE_UUID_BYTES 0xb3, 0x5d, 0x85, 0x18, 0xf2, 0x38, 0x60, 0xbb, \
                                 0x4b, 0x41, 0x98, 0x1c, 0x35, 0x34, 0xb5, 0xc5
enum { SETUP_GATT_APP_ID = 0x4d53, SETUP_ATTRIBUTES = 3 };
static const uint16_t primary_service = ESP_GATT_UUID_PRI_SERVICE;
static const uint16_t characteristic = ESP_GATT_UUID_CHAR_DECLARE;
static const uint8_t setup_service_uuid[] = { SETUP_SERVICE_UUID_BYTES };
static const uint8_t setup_characteristic_uuid[] = {
    0xb4, 0x5d, 0x85, 0x18, 0xf2, 0x38, 0x60, 0xbb,
    0x4b, 0x41, 0x98, 0x1c, 0x35, 0x34, 0xb5, 0xc5,
};
static const uint8_t setup_read = ESP_GATT_CHAR_PROP_BIT_READ, setup_version = 1;
static const esp_gatts_attr_db_t setup_attributes[SETUP_ATTRIBUTES] = {
    {{ESP_GATT_AUTO_RSP}, {ESP_UUID_LEN_16, (uint8_t *)&primary_service, ESP_GATT_PERM_READ,
                          sizeof(setup_service_uuid), sizeof(setup_service_uuid), (uint8_t *)setup_service_uuid}},
    {{ESP_GATT_AUTO_RSP}, {ESP_UUID_LEN_16, (uint8_t *)&characteristic, ESP_GATT_PERM_READ,
                          sizeof(setup_read), sizeof(setup_read), (uint8_t *)&setup_read}},
    {{ESP_GATT_AUTO_RSP}, {ESP_UUID_LEN_128, (uint8_t *)setup_characteristic_uuid, ESP_GATT_PERM_READ_ENCRYPTED,
                          sizeof(setup_version), sizeof(setup_version), (uint8_t *)&setup_version}},
};
/* Keep both service UUIDs in the primary advertisement for discovery. */
static uint8_t advertising_data[] = {
    2, 0x01, ESP_BLE_ADV_FLAG_GEN_DISC, 3, 0x03, 0x12, 0x18,
    3, 0x19, ESP_HID_APPEARANCE_GENERIC & 0xff, ESP_HID_APPEARANCE_GENERIC >> 8,
    /* C5B53435-1C98-414B-BB60-38F218855DB3, AccessorySetupKit discovery. */
    17, 0x07, SETUP_SERVICE_UUID_BYTES,
};
static uint8_t scan_response[] = {
    sizeof(SHUTTER_NAME), 0x09, 'M','o','s','a','i','c','o','-','S','h','u','t','t','e','r',
};
_Static_assert(sizeof(advertising_data) <= 31 && sizeof(scan_response) <= 31,
               "BLE legacy advertising limit");
static esp_ble_adv_params_t advertising_params = {
    /* Apple's recommended discovery interval is 20 ms (32 × 0.625 ms). */
    .adv_int_min = 0x20, .adv_int_max = 0x20, .adv_type = ADV_TYPE_IND,
    .own_addr_type = BLE_ADDR_TYPE_PUBLIC, .channel_map = ADV_CHNL_ALL,
    .adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY,
};

static struct {
    portMUX_TYPE lock;
    esp_hidd_dev_t *hid;
    TaskHandle_t worker;
    app_shutter_system_status_t status;
    esp_bd_addr_t peer;
    esp_bd_addr_t numeric_peer;
    bool started, hid_ready, setup_ready, identity_ready, adv_data_ready, scan_response_ready;
    bool peer_known, adv_pending, stop_pending;
    bool disconnect_pending, forget_pending, remove_after_disconnect, advertise_allowed;
} shutter = { .lock = portMUX_INITIALIZER_UNLOCKED };
static esp_gatt_if_t setup_interface = ESP_GATT_IF_NONE;

static void update_availability(void)
{
    shutter.status.available = shutter.hid_ready && shutter.setup_ready && shutter.identity_ready &&
                               shutter.adv_data_ready && shutter.scan_response_ready;
}

static void configure_identity(void)
{
    esp_bd_addr_t address;
    size_t length = sizeof(address);
    nvs_handle_t store;
    esp_err_t result = nvs_open("mos_shutter", NVS_READWRITE, &store);
    if (result == ESP_OK) {
        result = nvs_get_blob(store, "ble_identity", address, &length);
        /* Keep the public identity for units with existing bonds. */
        if (result == ESP_ERR_NVS_NOT_FOUND && esp_ble_get_bond_device_num() == 0) {
            result = esp_ble_gap_addr_create_static(address);
            if (result == ESP_OK) result = nvs_set_blob(store, "ble_identity", address, sizeof(address));
            if (result == ESP_OK) result = nvs_commit(store);
        }
        nvs_close(store);
        if (result == ESP_OK && (length != sizeof(address) || (address[0] & 0xc0) != 0xc0))
            result = ESP_ERR_INVALID_STATE;
    }
    if (result == ESP_OK && esp_ble_gap_set_rand_addr(address) == ESP_OK) return;
    if (result != ESP_ERR_NVS_NOT_FOUND) ESP_LOGW(TAG, "Continuing with public BLE identity");
    portENTER_CRITICAL(&shutter.lock);
    shutter.identity_ready = true;
    update_availability();
    portEXIT_CRITICAL(&shutter.lock);
}

static void address_text(const uint8_t *address, char text[18])
{
    snprintf(text, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
             address[0], address[1], address[2], address[3], address[4], address[5]);
}

static void refresh_bonds(void)
{
    int count = esp_ble_get_bond_device_num();
    if (count < 0) return;
    if (count > BONDS_SHOWN) count = BONDS_SHOWN;
    char saved[BONDS_SHOWN][18] = {{0}};
    if (count) {
        esp_ble_bond_dev_t *devices = calloc((size_t)count, sizeof(*devices));
        if (!devices) return;
        esp_err_t result = esp_ble_get_bond_device_list(&count, devices);
        if (result == ESP_OK) {
            for (int i = 0; i < count; ++i) address_text(devices[i].bd_addr, saved[i]);
        }
        free(devices);
        if (result != ESP_OK) return;
    }
    portENTER_CRITICAL(&shutter.lock);
    shutter.status.count = count;
    memcpy(shutter.status.bonded, saved, sizeof(saved));
    portEXIT_CRITICAL(&shutter.lock);
}

static esp_err_t advertise(void)
{
    portENTER_CRITICAL(&shutter.lock);
    bool start = shutter.status.available && shutter.status.enabled && shutter.advertise_allowed &&
                 !shutter.status.connected && !shutter.forget_pending &&
                 !shutter.status.advertising && !shutter.adv_pending && !shutter.stop_pending;
    if (start) shutter.adv_pending = true;
    portEXIT_CRITICAL(&shutter.lock);
    if (!start) return ESP_OK;
    esp_err_t result = esp_ble_gap_start_advertising(&advertising_params);
    if (result != ESP_OK) {
        portENTER_CRITICAL(&shutter.lock);
        shutter.adv_pending = false;
        shutter.status.pairing_code_plus_one = 0;
        shutter.status.error = result;
        portEXIT_CRITICAL(&shutter.lock);
    }
    return result;
}

static esp_err_t stop_advertising(void)
{
    portENTER_CRITICAL(&shutter.lock);
    bool stop = shutter.status.advertising && !shutter.stop_pending;
    if (stop) shutter.stop_pending = true;
    portEXIT_CRITICAL(&shutter.lock);
    if (!stop) return ESP_OK;
    esp_err_t result = esp_ble_gap_stop_advertising();
    if (result != ESP_OK) {
        portENTER_CRITICAL(&shutter.lock);
        shutter.stop_pending = false;
        portEXIT_CRITICAL(&shutter.lock);
    }
    return result;
}

static void gatts_event(esp_gatts_cb_event_t event, esp_gatt_if_t interface, esp_ble_gatts_cb_param_t *data)
{
    esp_err_t result = ESP_OK;
    if (event == ESP_GATTS_REG_EVT && data->reg.app_id == SETUP_GATT_APP_ID) {
        if (data->reg.status == ESP_GATT_OK) {
            setup_interface = interface;
            result = esp_ble_gatts_create_attr_tab(setup_attributes, interface, SETUP_ATTRIBUTES, 0);
        } else result = ESP_FAIL;
    } else if (interface != setup_interface || setup_interface == ESP_GATT_IF_NONE) {
        esp_hidd_gatts_event_handler(event, interface, data);
        return;
    } else if (event == ESP_GATTS_CREAT_ATTR_TAB_EVT) {
        if (data->add_attr_tab.status == ESP_GATT_OK && data->add_attr_tab.num_handle == SETUP_ATTRIBUTES)
            result = esp_ble_gatts_start_service(data->add_attr_tab.handles[0]);
        else result = ESP_FAIL;
    } else if (event == ESP_GATTS_START_EVT) {
        if (data->start.status == ESP_GATT_OK) {
            portENTER_CRITICAL(&shutter.lock);
            shutter.setup_ready = true;
            update_availability();
            portEXIT_CRITICAL(&shutter.lock);
            (void)advertise();
        } else result = ESP_FAIL;
    }
    if (result != ESP_OK) {
        portENTER_CRITICAL(&shutter.lock);
        shutter.status.error = result;
        portEXIT_CRITICAL(&shutter.lock);
        ESP_LOGE(TAG, "Shutter pairing service failed: %s", esp_err_to_name(result));
    }
}

static void hid_event(void *argument, esp_event_base_t base, int32_t event, void *data)
{
    (void)argument;
    (void)base;
    (void)data;
    bool remove = false;
    esp_bd_addr_t peer;
    portENTER_CRITICAL(&shutter.lock);
    if (event == ESP_HIDD_START_EVENT) {
        shutter.hid_ready = true;
        update_availability();
    } else if (event == ESP_HIDD_CONNECT_EVENT) {
        shutter.status.connected = true;
        shutter.status.advertising = false;
    } else if (event == ESP_HIDD_DISCONNECT_EVENT) {
        shutter.status.connected = shutter.status.encrypted = shutter.peer_known = false;
        shutter.status.pairing_code_plus_one = 0;
        shutter.status.peer[0] = '\0';
        shutter.disconnect_pending = false;
        remove = shutter.remove_after_disconnect;
        shutter.remove_after_disconnect = false;
        if (remove) memcpy(peer, shutter.peer, sizeof(peer));
    }
    portEXIT_CRITICAL(&shutter.lock);
    if (remove) {
        esp_err_t result = esp_ble_remove_bond_device(peer);
        if (result != ESP_OK) {
            portENTER_CRITICAL(&shutter.lock);
            shutter.forget_pending = false;
            shutter.status.error = result;
            portEXIT_CRITICAL(&shutter.lock);
        }
    }
    if (event == ESP_HIDD_START_EVENT) refresh_bonds();
    if (event == ESP_HIDD_START_EVENT || event == ESP_HIDD_DISCONNECT_EVENT) (void)advertise();
}

static void gap_event(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *data)
{
    if (event == ESP_GAP_BLE_NC_REQ_EVT) {
        portENTER_CRITICAL(&shutter.lock);
        bool enabled = shutter.status.enabled;
        if (enabled) {
            shutter.status.pairing_code_plus_one = data->ble_security.key_notif.passkey + 1;
            shutter.status.numeric_reply = 0;
            shutter.status.auth_result = 0;
            memcpy(shutter.numeric_peer, data->ble_security.key_notif.bd_addr, sizeof(shutter.numeric_peer));
        }
        portEXIT_CRITICAL(&shutter.lock);
        if (enabled) ESP_LOGI(TAG, "Secure pairing waiting for local confirmation");
        else (void)esp_ble_confirm_reply(data->ble_security.key_notif.bd_addr, false);
        return;
    }
    if (event == ESP_GAP_BLE_SEC_REQ_EVT) {
        portENTER_CRITICAL(&shutter.lock);
        bool enabled = shutter.status.enabled;
        portEXIT_CRITICAL(&shutter.lock);
        (void)esp_ble_gap_security_rsp(data->ble_security.ble_req.bd_addr, enabled);
        if (!enabled) (void)esp_ble_gap_disconnect(data->ble_security.ble_req.bd_addr);
        return;
    }
    if (event == ESP_GAP_BLE_AUTH_CMPL_EVT) {
        esp_ble_auth_cmpl_t *auth = &data->ble_security.auth_cmpl;
        char text[18];
        address_text(auth->bd_addr, text);
        portENTER_CRITICAL(&shutter.lock);
        bool enabled = shutter.status.enabled;
        shutter.status.encrypted = auth->success && enabled;
        shutter.status.auth_result = auth->success ? 0xff : auth->fail_reason;
        shutter.status.pairing_code_plus_one = 0;
        shutter.peer_known = true;
        memcpy(shutter.peer, auth->bd_addr, sizeof(shutter.peer));
        memcpy(shutter.status.peer, text, sizeof(text));
        portEXIT_CRITICAL(&shutter.lock);
        if (auth->success && enabled) ESP_LOGI(TAG, "Encrypted shutter link ready");
        if (!auth->success) ESP_LOGW(TAG, "BLE authentication failed: 0x%02x", auth->fail_reason);
        if (!auth->success || !enabled) (void)esp_ble_gap_disconnect(auth->bd_addr);
        refresh_bonds();
        return;
    }

    bool start = false, stop = false, bonds = false;
    portENTER_CRITICAL(&shutter.lock);
    switch (event) {
    case ESP_GAP_BLE_SET_STATIC_RAND_ADDR_EVT:
        if (data->set_rand_addr_cmpl.status == ESP_BT_STATUS_SUCCESS)
            advertising_params.own_addr_type = BLE_ADDR_TYPE_RANDOM;
        shutter.identity_ready = true;
        start = true;
        break;
    case ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT:
        shutter.adv_data_ready = data->adv_data_raw_cmpl.status == ESP_BT_STATUS_SUCCESS;
        if (!shutter.adv_data_ready) shutter.status.error = data->adv_data_raw_cmpl.status;
        start = true;
        break;
    case ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT:
        shutter.scan_response_ready = data->scan_rsp_data_raw_cmpl.status == ESP_BT_STATUS_SUCCESS;
        if (!shutter.scan_response_ready) shutter.status.error = data->scan_rsp_data_raw_cmpl.status;
        start = true;
        break;
    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
        shutter.adv_pending = false;
        shutter.status.advertising = data->adv_start_cmpl.status == ESP_BT_STATUS_SUCCESS &&
                                    !shutter.status.connected;
        shutter.status.error = data->adv_start_cmpl.status;
        if (data->adv_start_cmpl.status != ESP_BT_STATUS_SUCCESS)
            shutter.status.pairing_code_plus_one = 0;
        stop = !shutter.status.enabled;
        break;
    case ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT:
        shutter.stop_pending = false;
        shutter.status.error = data->adv_stop_cmpl.status;
        if (data->adv_stop_cmpl.status == ESP_BT_STATUS_SUCCESS) {
            shutter.status.advertising = false;
            shutter.status.pairing_code_plus_one = 0;
            start = true;
        }
        break;
    case ESP_GAP_BLE_REMOVE_BOND_DEV_COMPLETE_EVT:
        shutter.forget_pending = false;
        shutter.status.error = data->remove_bond_dev_cmpl.status;
        bonds = true;
        break;
    default:
        break;
    }
    update_availability();
    portEXIT_CRITICAL(&shutter.lock);
    if (event == ESP_GAP_BLE_SET_STATIC_RAND_ADDR_EVT) {
        if (data->set_rand_addr_cmpl.status == ESP_BT_STATUS_SUCCESS)
            ESP_LOGI(TAG, "Independent BLE identity active");
        else ESP_LOGW(TAG, "Cannot activate independent BLE identity, keeping public address");
    }
    if (stop) (void)stop_advertising();
    if (bonds) {
        refresh_bonds();
        start = true;
    }
    if (start) (void)advertise();
}

static void shutter_task(void *argument)
{
    (void)argument;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        portENTER_CRITICAL(&shutter.lock);
        bool ready = shutter.status.connected && shutter.status.encrypted && shutter.status.enabled &&
                     !shutter.disconnect_pending;
        portEXIT_CRITICAL(&shutter.lock);
        if (!ready) continue;
        uint8_t key = 1;
        esp_err_t result = esp_hidd_dev_input_set(shutter.hid, 0, REPORT_ID, &key, 1);
        if (result != ESP_OK) {
            ESP_LOGW(TAG, "Shutter press failed: %s", esp_err_to_name(result));
            continue;
        }
        vTaskDelay(pdMS_TO_TICKS(PRESS_MS));
        key = 0;
        result = esp_hidd_dev_input_set(shutter.hid, 0, REPORT_ID, &key, 1);
        ESP_LOGI(TAG, "Shutter report release: %s", esp_err_to_name(result));
        vTaskDelay(pdMS_TO_TICKS(300));
        ulTaskNotifyTake(pdTRUE, 0);
    }
}

esp_err_t app_shutter_system_start(bool enabled)
{
    if (shutter.started) return ESP_ERR_INVALID_STATE;
    shutter.started = true;
    shutter.status.enabled = enabled;
    shutter.advertise_allowed = true;
    snprintf(shutter.status.name, sizeof(shutter.status.name), "%s", SHUTTER_NAME);
    esp_bt_controller_config_t controller = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    esp_err_t result = esp_bt_controller_init(&controller);
    if (result == ESP_OK) result = esp_bt_controller_enable(ESP_BT_MODE_BTDM);
    if (result == ESP_OK) result = esp_bluedroid_init();
    if (result == ESP_OK) result = esp_bluedroid_enable();
    if (result == ESP_OK) result = esp_ble_gap_register_callback(gap_event);
    if (result == ESP_OK) result = esp_ble_gatts_register_callback(gatts_event);
    if (result == ESP_OK) configure_identity();
    uint8_t security = ESP_LE_AUTH_REQ_SC_MITM_BOND, io = ESP_IO_CAP_IO;
    uint8_t keys = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
    if (result == ESP_OK) result = esp_ble_gap_set_security_param(ESP_BLE_SM_AUTHEN_REQ_MODE, &security, 1);
    if (result == ESP_OK) result = esp_ble_gap_set_security_param(ESP_BLE_SM_IOCAP_MODE, &io, 1);
    if (result == ESP_OK) result = esp_ble_gap_set_security_param(ESP_BLE_SM_SET_INIT_KEY, &keys, 1);
    if (result == ESP_OK) result = esp_ble_gap_set_security_param(ESP_BLE_SM_SET_RSP_KEY, &keys, 1);
    if (result == ESP_OK) result = esp_ble_gap_set_device_name(SHUTTER_NAME);
    if (result == ESP_OK) result = esp_ble_gap_config_adv_data_raw(advertising_data, sizeof(advertising_data));
    if (result == ESP_OK) result = esp_ble_gap_config_scan_rsp_data_raw(scan_response, sizeof(scan_response));
    if (result == ESP_OK) result = esp_hidd_dev_init(&hid_config, ESP_HID_TRANSPORT_BLE, hid_event, &shutter.hid);
    if (result == ESP_OK) result = esp_ble_gatts_app_register(SETUP_GATT_APP_ID);
    if (result == ESP_OK && xTaskCreate(shutter_task, "shutter_key", 4096, NULL, 4, &shutter.worker) != pdPASS)
        result = ESP_ERR_NO_MEM;
    return result;
}

esp_err_t app_shutter_start(void) { return app_shutter_system_start(true); }

esp_err_t app_shutter_confirm_numeric_code(uint32_t code_plus_one)
{
    esp_bd_addr_t peer;
    portENTER_CRITICAL(&shutter.lock);
    bool pending = shutter.status.enabled && shutter.status.connected &&
                   code_plus_one && shutter.status.pairing_code_plus_one == code_plus_one;
    if (pending) {
        memcpy(peer, shutter.numeric_peer, sizeof(peer));
        shutter.status.pairing_code_plus_one = 0;
    }
    portEXIT_CRITICAL(&shutter.lock);
    esp_err_t result = pending ? esp_ble_confirm_reply(peer, true) : ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&shutter.lock);
    shutter.status.numeric_reply = result == ESP_OK ? 1 : 2;
    portEXIT_CRITICAL(&shutter.lock);
    ESP_LOGI(TAG, "Local shutter pairing confirmation: %s", esp_err_to_name(result));
    return result;
}

void app_shutter_system_status(app_shutter_system_status_t *out)
{
    if (!out) return;
    portENTER_CRITICAL(&shutter.lock);
    *out = shutter.status;
    out->pending = shutter.adv_pending || shutter.stop_pending || shutter.disconnect_pending || shutter.forget_pending;
    portEXIT_CRITICAL(&shutter.lock);
}

esp_err_t app_shutter_system_control(app_shutter_control_t command, const char *address)
{
    esp_bd_addr_t peer = {0};
    if (command == APP_SHUTTER_FORGET) {
        unsigned a[ESP_BD_ADDR_LEN];
        int used = 0;
        if (!address || strlen(address) != 17 ||
            sscanf(address, "%2x:%2x:%2x:%2x:%2x:%2x%n", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5], &used) != 6 ||
            used != 17) return ESP_ERR_INVALID_ARG;
        for (unsigned i = 0; i < ESP_BD_ADDR_LEN; ++i) peer[i] = a[i];
    }
    portENTER_CRITICAL(&shutter.lock);
    if (!shutter.status.available || shutter.disconnect_pending || shutter.forget_pending) {
        portEXIT_CRITICAL(&shutter.lock);
        return ESP_ERR_INVALID_STATE;
    }
    bool previous = shutter.status.enabled;
    bool previous_advertise = shutter.advertise_allowed;
    bool disconnect = shutter.status.connected && shutter.peer_known;
    switch (command) {
    case APP_SHUTTER_ENABLE:
        shutter.status.enabled = true;
        shutter.advertise_allowed = true;
        break;
    case APP_SHUTTER_DISABLE:
        shutter.status.enabled = false;
        break;
    case APP_SHUTTER_DISCONNECT:
        shutter.advertise_allowed = false;
        break;
    case APP_SHUTTER_FORGET:
        shutter.remove_after_disconnect = disconnect && !memcmp(peer, shutter.peer, sizeof(peer));
        shutter.forget_pending = true;
        break;
    default:
        portEXIT_CRITICAL(&shutter.lock);
        return ESP_ERR_INVALID_ARG;
    }
    disconnect = disconnect && (command == APP_SHUTTER_DISABLE || command == APP_SHUTTER_DISCONNECT ||
                                shutter.remove_after_disconnect);
    if (disconnect) {
        memcpy(peer, shutter.peer, sizeof(peer));
        shutter.disconnect_pending = true;
    }
    shutter.status.error = ESP_OK;
    portEXIT_CRITICAL(&shutter.lock);

    esp_err_t result = ESP_OK;
    if (command == APP_SHUTTER_ENABLE) result = advertise();
    else if (disconnect) result = esp_ble_gap_disconnect(peer);
    else if (command == APP_SHUTTER_FORGET) result = esp_ble_remove_bond_device(peer);
    else result = stop_advertising();

    if (result != ESP_OK) {
        portENTER_CRITICAL(&shutter.lock);
        shutter.status.error = result;
        shutter.status.enabled = previous;
        shutter.advertise_allowed = previous_advertise;
        shutter.disconnect_pending = shutter.forget_pending = shutter.remove_after_disconnect = false;
        portEXIT_CRITICAL(&shutter.lock);
    }
    return result;
}

esp_err_t app_shutter_trigger(void)
{
    portENTER_CRITICAL(&shutter.lock);
    bool ready = shutter.worker && shutter.status.connected && shutter.status.encrypted && shutter.status.enabled;
    portEXIT_CRITICAL(&shutter.lock);
    if (!ready) return ESP_ERR_INVALID_STATE;
    xTaskNotifyGive(shutter.worker);
    return ESP_OK;
}
