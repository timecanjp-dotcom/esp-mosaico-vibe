#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#define SCREEN_EDGE 480
#define MAX_JPEG_BYTES (256 * 1024)
typedef struct frame_display frame_display_t;
esp_err_t frame_display_create(frame_display_t **out);
uint8_t *frame_display_input(frame_display_t *display);
esp_err_t frame_display_present(frame_display_t *display, size_t length);
void frame_display_timing(frame_display_t *display, uint32_t *decode_us,
                          uint32_t *scale_us, uint32_t *lcd_us);
void frame_display_destroy(frame_display_t *display);
