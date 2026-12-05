#pragma once
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>
/* Start once after NVS/event loop. No runtime restart; lives until reboot. */
esp_err_t app_shutter_start(void);
/* Nonblocking; called from button task. Fails while unpaired/unencrypted. */
esp_err_t app_shutter_trigger(void);
/* Optional resident system management. No second NimBLE stack or reinit.
 * Commands are queued to the host task; status has no bond keys/passwords.
 * Disabling disconnects/stops advertising but retains the stack and bonds. */
typedef enum { APP_SHUTTER_ENABLE,APP_SHUTTER_DISABLE,APP_SHUTTER_DISCONNECT,APP_SHUTTER_FORGET } app_shutter_control_t;
typedef struct {
    bool available,enabled,connected,encrypted,pending,advertising;
    uint8_t count;
    int error;
    char name[32],peer[18],bonded[3][18];
    uint32_t pairing_code_plus_one; /* Local display only, zero when inactive. */
    uint8_t numeric_reply; /* 0 untouched, 1 queued, 2 rejected. */
    uint8_t auth_result; /* 0 no result, 0xff success, otherwise the stack failure reason. */
} app_shutter_system_status_t;
esp_err_t app_shutter_system_start(bool enabled);
esp_err_t app_shutter_system_control(app_shutter_control_t,const char *peer_address);
void app_shutter_system_status(app_shutter_system_status_t *out);
esp_err_t app_shutter_confirm_numeric_code(uint32_t code_plus_one);
