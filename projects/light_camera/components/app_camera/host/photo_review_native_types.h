#pragma once
#include "esp_gsp.h"
#include "mosaico_app_v2.h"
#include "mosaico_platform_v1.h"
#include "mosaico_media_v1.h"
#include "photo_share.h"
#include <stdatomic.h>
#include <stdio.h>
typedef struct platform_photo_review platform_photo_review_t;
typedef struct {
    esp_gsp_handle_t ui;
    platform_photo_review_t *photo_review;
    void *camera;
    const char *root;
    uint16_t *pixels;
    char foreground_id[49];
    bool closing,camera_keys_ready,canvas_visible;
    int64_t camera_keys_retry_us;
    atomic_uint app_actions;
} app_platform_t;
enum { PLATFORM_MAX_BYTES=262144 };
#define APP_STORAGE_ROOT (p->root)
#define ESP_LOGI(...) ((void)0)
void mosaico_interact_keys_set_active(bool);
int platform_present_jpeg(void *,const uint8_t *,size_t,mosaico_image_timing *);
int platform_image_close(app_platform_t *);
int platform_photo_review_open(void *);
int platform_photo_review_poll(void *,int32_t);
int platform_photo_review_close(void *);

int platform_photo_review_view(void *,mosaico_photo_review_view *);
int platform_photo_review_filename(void *,char *,size_t);
int platform_photo_review_delete(void *,uint32_t);
