#pragma once
#include "esp_err.h"
#define APP_STORAGE_ROOT "/apps"
/* Mount existing storage without formatting. Only an entirely erased new
 * app_store partition may be initialized. Existing unreadable data is retained.
 * Call once at boot, before starting UI/package workers. Never formats other
 * partitions. Mounted storage persists until reboot. */
esp_err_t app_storage_mount(void);
