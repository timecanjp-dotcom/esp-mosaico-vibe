#pragma once
#include "esp_err.h"
#include "mosaico_system_v1.h"
#include <stdbool.h>

typedef struct app_connectivity app_connectivity_t;
/* Boot once after NVS. All APIs are owner-task only; resident until reboot.
 * Network callbacks only set atomic event bits. No App owns the radio driver. */
esp_err_t app_connectivity_start(app_connectivity_t **out);
void app_connectivity_poll(app_connectivity_t *,uint64_t now_ms);
void app_connectivity_snapshot(app_connectivity_t *,mosaico_connection_snapshot_t *);
uint32_t app_connectivity_pairing_code_plus_one(const app_connectivity_t *);
esp_err_t app_connectivity_bt_confirm(uint32_t code_plus_one);
void app_connectivity_bt_pairing_status(uint8_t status[3]);
esp_err_t app_connectivity_wifi_enabled(app_connectivity_t *,bool enabled);
esp_err_t app_connectivity_scan(app_connectivity_t *);
esp_err_t app_connectivity_join(app_connectivity_t *,const char *ssid,const char *password);
esp_err_t app_connectivity_disconnect(app_connectivity_t *);
esp_err_t app_connectivity_forget(app_connectivity_t *);
/* Starts the system AP once. The desktop turns it off explicitly. */
esp_err_t app_connectivity_ap_acquire(app_connectivity_t *);
esp_err_t app_connectivity_ap_release(app_connectivity_t *);
bool app_connectivity_ap_active(const app_connectivity_t *);
/* Owner task only. The borrowed credential is available only while the AP is leased. */
const char *app_connectivity_ap_password(const app_connectivity_t *);
esp_err_t app_connectivity_bt_enabled(app_connectivity_t *,bool enabled);
esp_err_t app_connectivity_bt_disconnect(app_connectivity_t *);
esp_err_t app_connectivity_bt_forget(app_connectivity_t *,const char *address);
const mosaico_system_v1 *app_connectivity_services(app_connectivity_t *);
/* Drains only the current App's HTTP client job; does not disconnect system STA. */
int app_connectivity_client_close(app_connectivity_t *);
