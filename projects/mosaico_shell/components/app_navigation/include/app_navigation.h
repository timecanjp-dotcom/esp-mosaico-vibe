#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { APP_TOUCH_DOWN, APP_TOUCH_MOVE, APP_TOUCH_UP, APP_TOUCH_CANCEL } app_touch_phase_t;
typedef struct {
    bool tracking;
    int start_x, start_y;
    uint64_t start_ms;
} app_navigation_t;

/* Owner-task-only, allocation-free bottom-edge gesture recognition for 480x480.
 * Caller feeds contacts only while an app owns the foreground. Returns true
 * once on release after a valid upward gesture; never consumes ordinary taps.
 * Two contacts, cancellation, horizontal drift or >1200ms cancel the gesture. */
bool app_navigation_touch(app_navigation_t *navigation, app_touch_phase_t phase,
                          int x, int y, unsigned contacts, uint64_t time_ms);
