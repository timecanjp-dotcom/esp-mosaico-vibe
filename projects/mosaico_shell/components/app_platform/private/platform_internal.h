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
#include "mosaico_ui_v1.h"
#include "mosaico_audio_v1.h"
#include "mosaico_recorder_v1.h"
#include "mosaico_radio_v1.h"
#include "mosaico_motion_camera_v1.h"
#include "mosaico_module_mgr.h"
#include "app_orientation.h"
#include "camera_sound.h"
typedef struct platform_ui platform_ui_t;
typedef struct platform_camera platform_camera_t;
typedef struct platform_photo_share platform_photo_share_t;
typedef struct platform_photo_review platform_photo_review_t;
typedef struct platform_audio platform_audio_t;
typedef struct platform_recorder platform_recorder_t;
typedef struct platform_radio platform_radio_t;
#include <stdatomic.h>
enum { PLATFORM_MAX_BYTES=262144, PLATFORM_RGB_BYTES=480*480*2,
       PLATFORM_FILTER_BUTTON=BSP_BUTTON_NUM, PLATFORM_BUTTON_COUNT=BSP_BUTTON_NUM+1 };
typedef struct { uint8_t *bytes;size_t size; } platform_upload_t;
typedef struct {
    uint8_t *bytes;size_t capacity;
    atomic_bool borrowed;
} platform_rgb_t;
struct app_platform {
    app_connectivity_t *connectivity;
    mosaico_platform_v1 services;
    mosaico_media_v1 media;
    mosaico_ui_v1 ui_service;
    mosaico_audio_v1 audio_service;
    platform_audio_t *audio;
    mosaico_recorder_v1 recorder_service;
    platform_recorder_t *recorder;
    mosaico_radio_v1 radio_service;
    platform_radio_t *radio;
    SemaphoreHandle_t radio_catalog_lock;
    platform_ui_t *scene;
    app_orientation_t *orientation;
    camera_sound_t alignment_sound;
    bool (*return_home)(void *);esp_gsp_err_t (*prepare_hub)(void *);void *ui_owner;
    platform_camera_t *camera;
    uint32_t photo_saved;
    mosaico_motion_camera_v1 motion_camera_service;
    mosaico_module_lease_t motion_lease;
    mosaico_module_mgr_info_t motion_module;
    int motion_gpio;
    bool motion_gpio_ready, motion_screen_blank, motion_gpio_high;
    platform_photo_share_t *photo_share;
    platform_photo_review_t *photo_review;
    bool camera_keys_ready;int64_t camera_keys_retry_us;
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
    button_handle_t buttons[PLATFORM_BUTTON_COUNT];
    atomic_uint input;
    atomic_uint boot_presses,boot_clicks;
    atomic_bool screen_toggle;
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
esp_err_t platform_ap_http_open(httpd_handle_t, int);
int platform_error(app_platform_t *,const char *stage,esp_err_t error);

int platform_radio_close(void *context);
void platform_radio_services(app_platform_t *p);
void platform_camera_services(app_platform_t *p);
int platform_camera_close(void *context);

int platform_photo_share_open(void *);
int platform_photo_share_poll(void *);
int platform_photo_share_close(void *);

int platform_photo_review_open(void *);
int platform_photo_review_poll(void *,int32_t);
int platform_photo_review_close(void *);

void platform_ui_services(app_platform_t *);
void platform_audio_services(app_platform_t *);
void platform_recorder_services(app_platform_t *);
esp_err_t platform_phone_recording_list(httpd_req_t *);
esp_err_t platform_phone_recording_info(httpd_req_t *);
esp_err_t platform_phone_recording_audio(httpd_req_t *);
esp_err_t platform_phone_photo_start(httpd_handle_t,platform_photo_share_t **);
void platform_phone_photo_free(platform_photo_share_t *);
esp_err_t platform_phone_radio_start(httpd_handle_t,app_platform_t *,platform_radio_t **);
bool platform_ui_call(app_platform_t *,const char *);
int platform_recorder_close(app_platform_t *);
int platform_audio_close(void *);
int platform_ui_close(void *);
int platform_photo_share_view(void *,mosaico_photo_share_view *);
int platform_photo_review_view(void *,mosaico_photo_review_view *);
int platform_photo_review_filename(void *,char *,size_t);
int platform_photo_review_delete(void *,uint32_t expected_id);

bool platform_motion_camera_selected(const app_platform_t *);
void platform_motion_camera_services(app_platform_t *);
int platform_motion_camera_release(app_platform_t *);
int platform_motion_camera_wake(app_platform_t *);
int platform_motion_camera_capture(void *);
