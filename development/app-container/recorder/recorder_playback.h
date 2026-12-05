#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include "esp_err.h"

typedef struct {
    atomic_bool stop;
    atomic_uint position_samples;
    atomic_uint total_samples;
} recorder_playback_control_t;

typedef struct {
    void *context;
    esp_err_t (*write)(void *context, const void *pcm, size_t bytes, unsigned volume);
    void (*close)(void *context, bool drain);
    unsigned buffer_ms;
} recorder_pcm_output_t;

/* Start with stop false and both counters zero. Positions are 8 kHz mono
 * sample counts. During playback the position allows for the bounded I2S
 * queue delay. Natural completion publishes the total after the drain.
 *
 * Run in an exclusive board audio worker. The caller owns the open file and
 * keeps the selected recording alive through playback. volume is 0..100.
 * Request stop and join before closing the file or starting another audio
 * session. A stop is successful even when it happens before the first write.
 * Pass NULL for the speaker. A supplied output is already open and is closed
 * on all return paths. It receives 48 kHz stereo signed 16-bit PCM. */
esp_err_t recorder_play_wav(FILE *file, unsigned volume, recorder_playback_control_t *control,
                            const recorder_pcm_output_t *output);
