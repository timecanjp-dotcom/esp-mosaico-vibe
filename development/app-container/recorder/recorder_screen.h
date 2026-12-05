#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "mosaico_ui_v1.h"

/* The foreground owner calls these with its current recording state. The
 * controller updates scene visibility only. Audio commands remain separate. */
typedef struct {
    bool blank;
    bool auto_blank_done;
} recorder_screen_t;

/* Returns true when the event belongs to the display or is masked by it.
 * A wake touch is consumed before normal controls see it. */
bool recorder_screen_event(recorder_screen_t *screen, const mosaico_ui_v1 *ui,
                           uint16_t action, bool recording);
int recorder_screen_refresh(recorder_screen_t *screen, const mosaico_ui_v1 *ui,
                            bool recording, uint32_t elapsed_ms);
