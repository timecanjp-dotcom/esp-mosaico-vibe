#pragma once
#include "esp_err.h"
/* Start once after NVS/event loop. No runtime restart; lives until reboot. */
esp_err_t app_shutter_start(void);
/* Nonblocking; called from button task. Fails while unpaired/unencrypted. */
esp_err_t app_shutter_trigger(void);
