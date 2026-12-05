#pragma once

#include "esp_err.h"
#include "app_headphones_state.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    unsigned input_rate, output_rate, output_channels, phase, stream_id;
} app_headphones_pcm_t;

void app_headphones_snapshot(app_headphones_snapshot_t *out);
esp_err_t app_headphones_start(void);
esp_err_t app_headphones_scan(void);
esp_err_t app_headphones_connect(const char *address);
esp_err_t app_headphones_disconnect(void);
bool app_headphones_connected(void);
/* Desktop worker owns NVS I/O. Bluetooth callbacks only publish dirty state. */
void app_headphones_flush_devices(void);

/* Register the engineering interface after ESP-Iris startup. */
esp_err_t app_headphones_register(void);
/* Open from the playback worker. ESP_ERR_NOT_FOUND selects the speaker;
 * other errors indicate the selected headset cannot play. */
esp_err_t app_headphones_open(app_headphones_pcm_t *pcm);
/* Signed 16-bit interleaved PCM; input channels 1..2, volume 0..100. */
esp_err_t app_headphones_write(app_headphones_pcm_t *pcm, const void *data, size_t bytes,
                             unsigned rate, unsigned channels, unsigned volume);
/* Maximum queued PCM duration in milliseconds. */
unsigned app_headphones_buffer_ms(const app_headphones_pcm_t *pcm);
/* A natural end drains buffered PCM; a stop discards pending PCM. */
void app_headphones_close(bool drain);
