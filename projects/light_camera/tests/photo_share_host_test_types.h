#pragma once
#include "mosaico_app_v2.h"
#include "mosaico_media_v1.h"
#include "mosaico_system_v1.h"
#include "photo_share.h"
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
typedef int esp_err_t;
typedef int esp_gsp_err_t;
enum { ESP_OK=0,ESP_FAIL=-1,ESP_GSP_OK=0,ESP_GSP_ERR_TIMEOUT=263,
 HTTP_GET,HTTP_POST,HTTPD_400_BAD_REQUEST,WIFI_MODE_APSTA,WIFI_IF_STA,
 MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2,PLATFORM_RGB_BYTES=480*480*2,pdTRUE=1 };
typedef struct { uint32_t addr; } esp_ip4_addr_t;
typedef struct { esp_ip4_addr_t ip; } esp_netif_ip_info_t;
#define IPSTR "%u.%u.%u.%u"
#define IP2STR(ip) ((ip)->addr&255),(((ip)->addr>>8)&255),(((ip)->addr>>16)&255),(((ip)->addr>>24)&255)
typedef struct { int station; } esp_netif_t;
typedef struct { struct { uint8_t ssid[32],password[64]; } sta; } wifi_config_t;
typedef struct { int unused; } wifi_ap_record_t;
typedef struct fake_queue *QueueHandle_t;
typedef void *httpd_handle_t;
typedef struct { void *user_ctx;int method;size_t content_len;const char *uri; } httpd_req_t;
typedef struct { unsigned server_port,stack_size,recv_wait_timeout,send_wait_timeout,max_open_sockets;
 bool lru_purge_enable;bool (*uri_match_fn)(const char *,const char *,size_t); } httpd_config_t;
#define HTTPD_DEFAULT_CONFIG() {0}
typedef struct { const char *uri;int method;esp_err_t (*handler)(httpd_req_t *);void *user_ctx; } httpd_uri_t;
typedef struct { uint8_t *bytes;size_t capacity;atomic_bool borrowed; } platform_rgb_t;
typedef struct platform_photo_share platform_photo_share_t;
typedef struct app_platform { platform_photo_share_t *photo_share;char foreground_id[49];
 bool closing,wifi_initialized,wifi_started,canvas_active,canvas_visible;
 void *connectivity;httpd_handle_t server;
 esp_netif_t *netif;httpd_config_t http_config;platform_rgb_t rgb[2];void *ui;uint16_t canvas_bind;
} app_platform_t;
#define APP_STORAGE_ROOT "/not-a-device-test"
int platform_photo_share_open(void *);
int platform_photo_share_poll(void *);
int platform_photo_share_close(void *);
void esp_fill_random(void *,size_t);
int64_t esp_timer_get_time(void);
int esp_netif_get_ip_info(esp_netif_t *,esp_netif_ip_info_t *);
esp_netif_t *esp_netif_create_default_wifi_sta(void);
void esp_netif_destroy_default_wifi(esp_netif_t *);
int esp_wifi_set_mode(int);
int esp_wifi_disconnect(void);
int esp_wifi_set_config(int,const wifi_config_t *);
int esp_wifi_connect(void);
int esp_wifi_sta_get_ap_info(wifi_ap_record_t *);
QueueHandle_t xQueueCreate(unsigned,size_t);
int xQueueSend(QueueHandle_t,const void *,unsigned);
int xQueueReceive(QueueHandle_t,void *,unsigned);
void vQueueDelete(QueueHandle_t);
int httpd_resp_set_status(httpd_req_t *,const char *);
int httpd_resp_set_type(httpd_req_t *,const char *);
int httpd_resp_set_hdr(httpd_req_t *,const char *,const char *);
int httpd_resp_send_chunk(httpd_req_t *,const void *,size_t);
int httpd_resp_send_err(httpd_req_t *,int,const char *);
int httpd_req_get_hdr_value_str(httpd_req_t *,const char *,char *,size_t);
int httpd_req_recv(httpd_req_t *,char *,size_t);
int httpd_start(httpd_handle_t *,const httpd_config_t *);
int httpd_register_uri_handler(httpd_handle_t,const httpd_uri_t *);
bool httpd_uri_match_wildcard(const char *,const char *,size_t);
int platform_open_ap(void *,const char *,const char *,unsigned);
int platform_network_close(app_platform_t *);
int platform_image_close(app_platform_t *);
void *heap_caps_aligned_alloc(size_t,size_t,unsigned);
int esp_gsp_canvas_try_push(void *,uint16_t,const void *,size_t,void (*)(void *),void *);
int app_shell_photo_share_view(void *,const mosaico_photo_share_view *);
int app_shell_photo_share_hide(void *);

esp_netif_t *esp_netif_get_handle_from_ifkey(const char *);
void app_connectivity_snapshot(void *,mosaico_connection_snapshot_t *);
