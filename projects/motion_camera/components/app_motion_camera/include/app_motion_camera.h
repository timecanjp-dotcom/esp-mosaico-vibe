#pragma once

#include <stdbool.h>
#include "mosaico_media_v1.h"
#include "mosaico_motion_camera_v1.h"
#include "mosaico_ui_v1.h"

typedef struct {
    const mosaico_media_v1 *media;
    const mosaico_motion_camera_v1 *motion;
    const mosaico_ui_v1 *ui;
    uint64_t deadline, next_probe, next_capture, capture_timeout, last_tap;
    char capacity[24];
    unsigned page, notice, seconds, shown_notice, shown_page;
    bool high, pending, tapped, leaving;
} app_motion_camera_t;

/* Single owner, tick with the host monotonic clock in microseconds. */
void app_motion_camera_init(app_motion_camera_t *, const mosaico_media_v1 *,
                            const mosaico_motion_camera_v1 *, const mosaico_ui_v1 *);
int app_motion_camera_poll(app_motion_camera_t *, uint64_t now);
