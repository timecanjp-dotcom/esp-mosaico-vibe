/* BLE HID consumer Volume Increment shutter. Based on the pinned ESP-IDF
 * esp_hid_device example APIs; no camera data traverses Bluetooth. */
#include "app_shutter.h"
#include <stdatomic.h>
#include <string.h>
#include "esp_hidd.h"
#include "esp_log.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "store/config/ble_store_config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* NimBLE store initialization is exported without a header declaration,
 * matching ESP-IDF's esp_hid_device example. */
void ble_store_config_init(void);

#define SHUTTER_NAME "Mosaico-Shutter"
#define REPORT_ID 1
#define PRESS_MS 80
static const char *TAG = "ble_shutter";
/* One-bit consumer control Volume Increment; remaining bits are constant. */
static const uint8_t report_map[] = {
    0x05,0x0c, 0x09,0x01, 0xa1,0x01, 0x85,REPORT_ID,
    0x09,0xe9, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x01,
    0x81,0x02, 0x75,0x07, 0x95,0x01, 0x81,0x03, 0xc0
};
static esp_hid_raw_report_map_t maps[] = {
    {.data = report_map, .len = sizeof(report_map)}
};
static const esp_hid_device_config_t hid_config = {
    .vendor_id = 0xffff, .product_id = 1, .version = 0x0100,
    .device_name = SHUTTER_NAME, .manufacturer_name = "Mosaico prototype",
    .serial_number = "", .report_maps = maps, .report_maps_len = 1
};
/* Single service persists until reboot. NimBLE callbacks own connection state;
 * worker owns report press/release; button callback only notifies the worker. */
static struct {
    esp_hidd_dev_t *hid;
    TaskHandle_t worker;
    atomic_bool ready;
    bool started;
    uint8_t address_type;
} shutter;

static int advertise(void);
static int gap_event(struct ble_gap_event *event, void *argument)
{
    (void)argument;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        atomic_store(&shutter.ready, false);
        if (event->connect.status != 0) return advertise();
        /* Just Works bonding, with link encryption required before a key is sent. */
        {
            int rc = ble_gap_security_initiate(event->connect.conn_handle);
            if (rc != 0 && rc != BLE_HS_EALREADY)
                ESP_LOGW(TAG, "security request failed: %d", rc);
        }
        break;
    case BLE_GAP_EVENT_ENC_CHANGE: {
        struct ble_gap_conn_desc connection;
        bool ready = event->enc_change.status == 0 &&
            ble_gap_conn_find(event->enc_change.conn_handle, &connection) == 0 &&
            connection.sec_state.encrypted;
        atomic_store(&shutter.ready, ready);
        ESP_LOGI(TAG, "encrypted shutter link: %s", ready ? "ready" : "not ready");
        break;
    }
    case BLE_GAP_EVENT_DISCONNECT:
        atomic_store(&shutter.ready, false);
        ESP_LOGI(TAG, "disconnected; advertising again");
        return advertise();
    case BLE_GAP_EVENT_ADV_COMPLETE:
        return advertise();
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        /* Preserve existing bonds; never silently erase peer credentials. */
        ESP_LOGW(TAG, "repeat pairing refused; existing bond retained");
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    default:
        break;
    }
    return 0;
}

static int advertise(void)
{
    static const ble_uuid16_t uuid = BLE_UUID16_INIT(0x1812);
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (const uint8_t *)SHUTTER_NAME;
    fields.name_len = sizeof(SHUTTER_NAME) - 1;
    fields.name_is_complete = 1;
    fields.appearance = ESP_HID_APPEARANCE_GENERIC;
    fields.appearance_is_present = 1;
    fields.uuids16 = &uuid;
    fields.num_uuids16 = 1;
    fields.uuids16_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) { ESP_LOGE(TAG, "advertising fields failed: %d", rc); return rc; }
    const struct ble_gap_adv_params params = {
        .conn_mode = BLE_GAP_CONN_MODE_UND, .disc_mode = BLE_GAP_DISC_MODE_GEN,
        .itvl_min = BLE_GAP_ADV_ITVL_MS(100), .itvl_max = BLE_GAP_ADV_ITVL_MS(150)
    };
    rc = ble_gap_adv_start(shutter.address_type, NULL, BLE_HS_FOREVER,
                           &params, gap_event, NULL);
    if (rc != 0) ESP_LOGE(TAG, "advertising failed: %d", rc);
    return rc;
}

static void host_synced(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) rc = ble_hs_id_infer_auto(0, &shutter.address_type);
    if (rc == 0) rc = advertise();
    if (rc != 0) ESP_LOGE(TAG, "host synchronization failed: %d", rc);
}

static void hid_event(void *argument, esp_event_base_t base, int32_t id, void *data)
{
    (void)argument; (void)base; (void)data;
    if (id == ESP_HIDD_DISCONNECT_EVENT) atomic_store(&shutter.ready, false);
}

static int preserve_bonds(struct ble_store_status_event *event, void *argument)
{
    (void)event; (void)argument;
    ESP_LOGW(TAG, "bond storage full; existing peer retained");
    return BLE_HS_ESTORE_CAP;
}

static void host_task(void *argument)
{
    (void)argument;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void shutter_task(void *argument)
{
    (void)argument;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (!atomic_load(&shutter.ready)) continue;
        uint8_t press = 1, release = 0;
        esp_err_t err = esp_hidd_dev_input_set(shutter.hid, 0, REPORT_ID, &press, 1);
        if (err != ESP_OK) { ESP_LOGW(TAG, "key press rejected: %s", esp_err_to_name(err)); continue; }
        vTaskDelay(pdMS_TO_TICKS(PRESS_MS));
        /* Always release after a successful press. No repeat or long hold. */
        err = esp_hidd_dev_input_set(shutter.hid, 0, REPORT_ID, &release, 1);
        ESP_LOGI(TAG, "shutter key released: %s", esp_err_to_name(err));
        vTaskDelay(pdMS_TO_TICKS(300));
        ulTaskNotifyTake(pdTRUE, 0); /* Coalesce repeated clicks during a shot. */
    }
}

esp_err_t app_shutter_start(void)
{
    if (shutter.started) return ESP_ERR_INVALID_STATE;
    shutter.started = true; /* Failed startup requires reboot, not partial retry. */
    atomic_init(&shutter.ready, false);
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) return err;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sync_cb = host_synced; /* esp_hidd chains this hook. */
    ble_hs_cfg.store_status_cb = preserve_bonds;
    ble_store_config_init();
    err = esp_hidd_dev_init(&hid_config, ESP_HID_TRANSPORT_BLE, hid_event, &shutter.hid);
    if (err != ESP_OK) { nimble_port_deinit(); return err; }
    if (xTaskCreate(shutter_task, "shutter_key", 4096, NULL, 4, &shutter.worker) != pdPASS) {
        esp_hidd_dev_deinit(shutter.hid);
        shutter.hid = NULL;
        nimble_port_deinit();
        return ESP_ERR_NO_MEM;
    }
    nimble_port_freertos_init(host_task);
    ESP_LOGI(TAG, "Pair %s in iPhone Settings > Bluetooth; double-click AI to shoot", SHUTTER_NAME);
    return ESP_OK;
}

esp_err_t app_shutter_trigger(void)
{
    if (!shutter.worker || !atomic_load(&shutter.ready)) return ESP_ERR_INVALID_STATE;
    xTaskNotifyGive(shutter.worker);
    return ESP_OK;
}
