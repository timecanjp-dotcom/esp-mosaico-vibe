// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "esp_gsp_esp_lcd.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Initialize the BSP display and optional touch; fill non-NULL out_config.
 * Call once at boot before GSP; hardware ownership and timing: ../README.md.
 * Returns ESP_OK or an initialization error; output unchanged on failure. */
esp_err_t app_display_init(esp_gsp_esp_lcd_config_t *out_config);
/* Desktop owner only, after LCD startup. 10..100 percent; own NVS namespace.
 * set reports persistence errors; get still reflects applied hardware brightness. */
esp_err_t app_display_brightness_restore(void);
esp_err_t app_display_brightness_set(unsigned percent);
unsigned app_display_brightness_get(void);
typedef enum {
    APP_DISPLAY_BLANK_BUTTON = 1,
    APP_DISPLAY_BLANK_MOTION_CAMERA = 2,
} app_display_blank_reason_t;
/* Desktop owner only. Either reason can keep the panel dark. */
esp_err_t app_display_blank_set(app_display_blank_reason_t reason, bool blank);
bool app_display_blank_get(app_display_blank_reason_t reason);

#ifdef __cplusplus
}
#endif
