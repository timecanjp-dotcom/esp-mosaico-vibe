#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

enum { MOSAICO_INTERACT_KEY_L=1, MOSAICO_INTERACT_KEY_R=2 };
/* One container-owner task calls this resident service. The validated slot,
 * GPIO buttons and callback contexts remain owned until reboot, including
 * partial button initialization failures. No callback enters application ELF code. */
esp_err_t mosaico_interact_keys_start(void);
/* Changing foreground state discards pending/held keys; long holds never repeat. */
void mosaico_interact_keys_set_active(bool active);
/* GPIO presses are debounced by iot_button; removal suppresses queued events.
 * shortcut: repeated presses between polls coalesce; use a queue for burst capture. */
esp_err_t mosaico_interact_keys_take(uint32_t *events);

/* Optional shared access to the resident interaction slot for non-key inputs.
 * Owner task only. A successful lookup does not acquire a second lease. */
esp_err_t mosaico_interact_keys_slot(unsigned *slot);
