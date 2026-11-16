#pragma once
#include "esp_err.h"
#include "app_runtime.h"
#include "mosaico_system_v1.h"
enum { APP_LOADER_OPEN=-10, APP_LOADER_SEEK=-11, APP_LOADER_LENGTH=-12,
       APP_LOADER_INPUT_MEMORY=-13, APP_LOADER_READ=-14, APP_LOADER_CONTEXT_MEMORY=-15,
       APP_LOADER_INIT=-16, APP_LOADER_RELOCATE=-17, APP_LOADER_PUBLISH=-18 };
/* Hardware loader proof only, not the launcher or an installer. No device writes. */
esp_err_t app_loader_probe(void);
/* Load ABI 2 files from an already mounted filesystem. No mount/format/write.
 * Caller supplies a package-store-validated path; entry only publishes metadata. */
app_runtime_driver_t app_loader_file_driver(void);
/* Optional platform extension; table must outlive all loaded images. */
app_runtime_driver_t app_loader_platform_driver(const struct mosaico_platform_v1 *platform);
typedef struct {
    const struct mosaico_platform_v1 *platform;
    const mosaico_system_v1 *system;
} app_loader_system_context_t;
/* Resident context/table pointers, owned by the container until reboot. */
app_runtime_driver_t app_loader_system_driver(const app_loader_system_context_t *);
