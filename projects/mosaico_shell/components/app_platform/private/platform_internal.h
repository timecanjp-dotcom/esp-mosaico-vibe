#pragma once
#include "app_platform.h"
#include "app_connectivity.h"
#include "driver/jpeg_decode.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "bsp/button.h"
#include "mosaico_media_v1.h"
typedef struct platform_camera platform_camera_t;
typedef struct platform_photo_share platform_photo_share_t;
#include <stdatomic.h>
enum { PLATFORM_MAX_BYTES=262144, PLATFORM_RGB_BYTES=480*480*2 };
typedef struct { uint8_t *bytes;size_t size; } platform_upload_t;
typedef struct {
    uint8_t *bytes;size_t capacity;
    atomic_bool borrowed;
} platform_rgb_t;
struct app_platform {
    app_connectivity_t *connectivity;
    mosaico_platform_v1 services;
    mosaico_media_v1 media;
    platform_camera_t *camera;
    platform_photo_share_t *photo_share;
    char foreground_id[49];
    atomic_uint app_actions;
    esp_gsp_handle_t ui;
    uint16_t canvas_bind, visible_bind;
    esp_netif_t *netif;
    httpd_handle_t server;
    wifi_init_config_t wifi_init;
    wifi_config_t wifi_config;
    httpd_config_t http_config;
    QueueHandle_t free_uploads,latest_upload;
    uint8_t *uploads[3];
    const uint8_t *leased_upload;
    size_t max_bytes;
    char post_path[32],info_path[32],mime[32],response_header[32];
    char info[512],info_snapshot[512],scale[8],scale_snapshot[8];
    portMUX_TYPE info_lock;
    jpeg_decoder_handle_t decoder;
    uint8_t *jpeg_input;
    platform_rgb_t rgb[2];
    button_handle_t buttons[BSP_BUTTON_NUM];
    atomic_uint input;
    int last_error;
    bool netif_stack_ready,wifi_initialized,wifi_started,canvas_active,canvas_visible,closing;
};
int platform_open_ap(void *,const char *,const char *,unsigned);
int platform_open_http(void *,unsigned,const char *,const char *,const char *,const char *,size_t);
int platform_set_info(void *,const char *,const char *);
int platform_take_upload(void *,const uint8_t **,size_t *);
int platform_release_upload(void *,const uint8_t *);
int platform_present_jpeg(void *,const uint8_t *,size_t,mosaico_image_timing *);
int platform_image_close(app_platform_t *);
int platform_network_close(app_platform_t *);
int platform_error(app_platform_t *,const char *stage,esp_err_t error);

void platform_camera_services(app_platform_t *p);
int platform_camera_close(void *context);

int platform_photo_share_open(void *);
int platform_photo_share_poll(void *);
int platform_photo_share_close(void *);
