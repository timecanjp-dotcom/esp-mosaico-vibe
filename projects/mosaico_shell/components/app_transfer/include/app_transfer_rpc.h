#pragma once
#include "esp_err.h"
#include <stdbool.h>
typedef struct app_transfer_rpc app_transfer_rpc_t;
/* Startup only, after Iris and mounted storage. A single owner subsequently
 * calls poll/busy; callbacks only copy bounded messages. Lives until reboot. */
esp_err_t app_transfer_rpc_start(const char *root, app_transfer_rpc_t **out);
/* Owner task only. allow_write must mean runtime is fully HOME. Returns true
 * only after successful activation, so the owner can refresh its catalog. */
bool app_transfer_rpc_poll(app_transfer_rpc_t *rpc, bool allow_write);
bool app_transfer_rpc_busy(app_transfer_rpc_t *rpc);
