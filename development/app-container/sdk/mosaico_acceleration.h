#pragma once
#include <stdint.h>

/* Snapshot of the board accelerometer in g, at rest pointing upward.
 * X/Y follow screen right/down at display rotation 0. Z is the sensor's
 * board-normal axis. rotation is the current applied display angle in degrees.
 * Timestamp uses the same monotonic clock as platform.time_us, in ms. */
typedef struct mosaico_acceleration {
    float x_g, y_g, z_g;
    uint32_t rotation;
    uint64_t sample_ms;
} mosaico_acceleration;
