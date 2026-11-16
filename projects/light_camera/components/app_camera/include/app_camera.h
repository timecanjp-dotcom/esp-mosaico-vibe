#pragma once
#include "mosaico_media_v1.h"
#include "mosaico_app_v2.h"
#include <stdbool.h>
enum { CAMERA_EDGE=480, CAMERA_PIXELS=480*480, CAMERA_FILTERS=5 };
typedef struct {
    const mosaico_media_v1 *media;
    mosaico_camera_view view;
    uint64_t next_frame_us, feedback_until_us;
    bool available, shutter_pending, file_open, sharing, share_starting, share_closing;
} app_camera_t;
void app_camera_filter(uint16_t *pixels, size_t count, unsigned filter);
int app_camera_start(app_camera_t *, const mosaico_media_v1 *);
int app_camera_poll(app_camera_t *, uint32_t button_events, uint64_t now_us);
int app_camera_stop(app_camera_t *);
