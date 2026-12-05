#pragma once

#include <stdbool.h>
#include "mosaico_acceleration.h"
#include "mosaico_platform_v1.h"
#include "mosaico_ui_v1.h"

enum { HOURGLASS_CELL_CAPACITY = 627, HOURGLASS_FLIGHT_CAPACITY = 28, HOURGLASS_PATH_STEPS = 5 };
typedef enum {
    HOURGLASS_FREE, HOURGLASS_SETUP, HOURGLASS_ARMED, HOURGLASS_RUNNING, HOURGLASS_DONE,
} hourglass_mode_t;

typedef struct {
    uint32_t start_us;
    uint16_t path[HOURGLASS_PATH_STEPS+1];
    uint8_t steps;
    int16_t x, y;
    bool active, shown;
} hourglass_flight_t;

typedef struct {
    const mosaico_platform_v1 *platform;
    hourglass_mode_t mode;
    uint64_t next_poll, upright_since, end_at, impulse_at;
    mosaico_acceleration previous;
    float impulse[3], gravity_x, gravity_y;
    unsigned preset, rotation, frame, scan;
    uint8_t grains[HOURGLASS_CELL_CAPACITY], shown[HOURGLASS_CELL_CAPACITY];
    bool in_flight[HOURGLASS_CELL_CAPACITY];
    hourglass_flight_t flights[HOURGLASS_FLIGHT_CAPACITY];
    uint8_t digits[2][4];
    int shown_mode;
    const char *free_status, *time_status;
    bool have_sample, invalid_duration, shown_invalid;
} app_hourglass_t;

/* Container owner task only. The poll time is monotonic microseconds. */
void app_hourglass_init(app_hourglass_t *, const mosaico_platform_v1 *);
int app_hourglass_poll(app_hourglass_t *, uint64_t now_us);
