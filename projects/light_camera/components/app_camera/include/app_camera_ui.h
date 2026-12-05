#pragma once
#include "app_camera.h"
#include "mosaico_ui_v1.h"
/* App-owned view state. Only the foreground task uses this object. */
typedef struct {
    const mosaico_ui_v1 *service;
    const mosaico_media_v1 *media;
    app_camera_output_t output;
    mosaico_camera_view camera;
    mosaico_photo_review_view review;
    mosaico_photo_share_view share;
    uint32_t screen,remaining,review_flags;
    bool failed;
    char text[64];
} app_camera_ui_t;
void app_camera_ui_init(app_camera_ui_t *,const mosaico_ui_v1 *,const mosaico_media_v1 *);
