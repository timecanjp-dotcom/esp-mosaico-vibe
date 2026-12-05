#pragma once
#include "esp_gsp.h"
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct app_orientation app_orientation_t;
typedef struct {
    unsigned degrees,target;
    float x_g,y_g,z_g;
    int error;
    bool enabled,sample_valid;
    uint64_t sample_ms;
} app_orientation_status_t;
/* Boot once after GSP/BSP startup, then poll only from the app manager task.
 * IMU unavailable is nonfatal: a status-bearing disabled context is returned.
 * Context, IMU and paused-render token (if any) remain owned until reboot. */
esp_err_t app_orientation_start(esp_gsp_handle_t ui,app_orientation_t **out);
void app_orientation_poll(app_orientation_t *orientation,uint64_t now_ms);
/* Render-task notification only: no I/O or blocking. Defer rotation until release. */
void app_orientation_touch(app_orientation_t *orientation,bool pressed);
/* Thread-safe bounded read for diagnostics. */
void app_orientation_status(app_orientation_t *orientation,app_orientation_status_t *out);

/* Owner-task retarget. NULL parks during handoff. A locked scene keeps the
 * current display/touch direction and still receives accelerometer samples.
 * Refuses an outstanding pause. */
esp_err_t app_orientation_set_ui(app_orientation_t *,esp_gsp_handle_t,bool lock_rotation);
