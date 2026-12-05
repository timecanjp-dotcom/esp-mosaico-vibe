#pragma once
#include "esp_err.h"
#include "app_runtime.h"
#include "mosaico_system_v1.h"
enum { APP_LOADER_OPEN=-10, APP_LOADER_SEEK=-11, APP_LOADER_LENGTH=-12,
       APP_LOADER_INPUT_MEMORY=-13, APP_LOADER_READ=-14, APP_LOADER_CONTEXT_MEMORY=-15,
       APP_LOADER_INIT=-16, APP_LOADER_RELOCATE=-17, APP_LOADER_PUBLISH=-18 };
typedef struct {
    const struct mosaico_platform_v1 *platform;
    const mosaico_system_v1 *system;
} app_loader_system_context_t;
/* Load store-validated ABI 2 files from mounted storage. No storage writes.
 * The context and optional service tables outlive all loaded images. */
app_runtime_driver_t app_loader_system_driver(const app_loader_system_context_t *);
