#pragma once
#include "esp_err.h"
/* Start once from app_main. Owns panel, JPEG engine, AP and HTTP server until
 * reboot. Public API is single-caller; startup failure rolls back its resources. */
esp_err_t app_receiver_start(void);
