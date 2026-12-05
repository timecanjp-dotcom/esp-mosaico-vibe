#pragma once

#include "mosaico_recorder_v1.h"
#include "recorder_screen.h"

typedef struct {
    const mosaico_recorder_v1 *audio;
    const mosaico_ui_v1 *ui;
    recorder_screen_t screen;
    unsigned page, index, delete_return_page;
    uint32_t duration_ms, record_limit_ms, delete_target, last_state, last_second, last_percent;
    bool page_dirty, stopping, list_has_recording;
} app_recorder_t;

int app_recorder_start(app_recorder_t *, const mosaico_recorder_v1 *, const mosaico_ui_v1 *);
int app_recorder_poll(app_recorder_t *);
