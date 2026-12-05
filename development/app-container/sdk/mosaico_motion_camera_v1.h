#pragma once

#include <stdint.h>

#define MOSAICO_MOTION_CAMERA_ABI 1u
enum { MOSAICO_MOTION_MISSING, MOSAICO_MOTION_CLEAR, MOSAICO_MOTION_DETECTED };

/* Optional foreground service scoped to motion_camera. Owner-task calls only.
 * sensor returns a level, claiming the official interaction module on demand.
 * The host releases the sensor and restores brightness on foreground close.
 * capture requires an open media camera and blanked display. BUSY means no still
 * was published and the caller may retry. Successful stills use the shared album. */
typedef struct mosaico_motion_camera_v1 {
    uint32_t abi, size;
    void *context;
    int (*sensor)(void *, uint32_t *level);
    int (*blank)(void *, uint32_t enabled);
    int (*capture)(void *);
    int (*home)(void *);
} mosaico_motion_camera_v1;
