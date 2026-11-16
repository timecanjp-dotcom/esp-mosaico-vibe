#pragma once
#include "esp_err.h"
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    const char *app_id;
    const char *executable;
    uint32_t version;
} app_desktop_mirror_t;

/* Boot once. Optional mirror record must come from a verified package catalog
 * on an already mounted filesystem. Strings are copied. NULL means no installed
 * app: show an honest empty desktop, not a simulated working mirror service.
 * Failed hardware/UI startup retains live callback resources until reboot. */
/* catalog_invalid shows a package error while keeping the desktop available. */
esp_err_t app_desktop_start(const app_desktop_mirror_t *mirror, bool catalog_invalid);
