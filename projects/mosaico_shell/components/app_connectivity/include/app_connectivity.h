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
esp_err_t app_connectivity_wifi_enabled(app_connectivity_t *,bool enabled);
esp_err_t app_connectivity_scan(app_connectivity_t *);
esp_err_t app_connectivity_join(app_connectivity_t *,const char *ssid,const char *password);
esp_err_t app_connectivity_disconnect(app_connectivity_t *);
esp_err_t app_connectivity_forget(app_connectivity_t *);
esp_err_t app_connectivity_ap_acquire(app_connectivity_t *,const char *,const char *,unsigned);
esp_err_t app_connectivity_ap_release(app_connectivity_t *);
esp_err_t app_connectivity_bt_enabled(app_connectivity_t *,bool enabled);
esp_err_t app_connectivity_bt_disconnect(app_connectivity_t *);
esp_err_t app_connectivity_bt_forget(app_connectivity_t *,const char *address);
const mosaico_system_v1 *app_connectivity_services(app_connectivity_t *);
/* Drains only the current App's HTTP client job; does not disconnect system STA. */
int app_connectivity_client_close(app_connectivity_t *);
