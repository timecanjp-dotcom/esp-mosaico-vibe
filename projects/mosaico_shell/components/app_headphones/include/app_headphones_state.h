#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { APP_HEADPHONES_ADDRESS_BYTES = 6, APP_HEADPHONES_MAX_RESULTS = 8 };
typedef enum {
    APP_HEADPHONES_IDLE, APP_HEADPHONES_SCANNING, APP_HEADPHONES_CONNECTING,
    APP_HEADPHONES_CONNECTED, APP_HEADPHONES_DISCONNECTING,
} app_headphones_state_t;
typedef struct {
    uint8_t address[APP_HEADPHONES_ADDRESS_BYTES];
    char name[32];
} app_headphones_device_t;
typedef struct {
    bool available, ready, searched;
    app_headphones_state_t state;
    int32_t error;
    unsigned count, saved_count;
    uint8_t peer[APP_HEADPHONES_ADDRESS_BYTES];
    app_headphones_device_t devices[APP_HEADPHONES_MAX_RESULTS];
} app_headphones_snapshot_t;

