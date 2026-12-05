#pragma once
#include "app_connectivity.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include <stdatomic.h>
typedef struct app_http_client app_http_client_t;
struct app_connectivity {
    portMUX_TYPE lock;
    mosaico_system_v1 services;
    mosaico_connection_snapshot_t snapshot;
    mosaico_bt_snapshot_t bt_previous;
    uint32_t pairing_code_plus_one;
    nvs_handle_t nvs;
    bool have_nvs,initialized,storage_ready,started,sta_enabled,have_profile,connecting;
    bool ap_leased,suspended,user_disconnected,save_candidate,candidate_attempted,sntp_started,bt_saved;
    unsigned failures;
    uint64_t now_ms,retry_ms,connect_deadline,scan_deadline;
    char saved_ssid[33],saved_password[65],candidate_ssid[33],candidate_password[65];
    struct { uint32_t version;char ssid[33],password[65]; } profile;
    esp_netif_t *sta,*ap;
    esp_event_handler_instance_t wifi_events,ip_events;
    atomic_uint events;
    atomic_int disconnect_reason;
    wifi_init_config_t init_config;
    wifi_config_t sta_config,ap_config;
    wifi_ap_record_t records[MOSAICO_WIFI_NETWORKS],current_ap;
    app_http_client_t *http;
};
enum { CONNECTION_EVENT_WIFI=1,CONNECTION_EVENT_SCAN=2 };
int connection_http_start(void *,const char *,unsigned,const char *,const uint8_t *,size_t,uint32_t *);
int connection_http_read(void *,uint32_t,size_t,uint8_t *,size_t,size_t *,mosaico_http_result_t *);
int connection_http_finish(void *,uint32_t);
void connection_wifi_error(app_connectivity_t *,esp_err_t);
