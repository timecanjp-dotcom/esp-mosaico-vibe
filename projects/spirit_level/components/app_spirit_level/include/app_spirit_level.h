#pragma once

#include <stdbool.h>
#include "mosaico_acceleration.h"
#include "mosaico_platform_v1.h"
#include "mosaico_ui_v1.h"

typedef struct {
    float x, y;
} level_angles_t;

typedef struct {
    const mosaico_platform_v1 *platform;
    uint64_t next_us, sample_ms, calibrate_until, notice_until;
    float gravity[3], last[3];
    level_angles_t zero[2];
    unsigned stable_samples, rotation;
    bool sampled, vertical, calibrated, announced;
    int sent_angle_x, sent_angle_y, sent_mode;
    uint16_t sent_indicator;
    const char *sent_status;
} app_spirit_level_t;

void app_spirit_level_init(app_spirit_level_t *, const mosaico_platform_v1 *);
int app_spirit_level_poll(app_spirit_level_t *, uint64_t now_us);
