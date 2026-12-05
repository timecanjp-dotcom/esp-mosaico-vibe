#pragma once

#include <stdatomic.h>
#include <stdio.h>
#include "esp_err.h"

typedef enum {
    RECORDER_CAPTURE_RECORD,
    RECORDER_CAPTURE_PAUSE,
    RECORDER_CAPTURE_STOP
} recorder_capture_command_t;

typedef enum {
    RECORDER_CAPTURE_STARTING,
    RECORDER_CAPTURE_RECORDING,
    RECORDER_CAPTURE_PAUSED,
    RECORDER_CAPTURE_FINISHED,
    RECORDER_CAPTURE_FAILED
} recorder_capture_state_t;

typedef struct {
    atomic_uint command;
    atomic_uint state;
    atomic_uint samples;
} recorder_capture_control_t;

/* Initialize atomics to RECORD, STARTING and zero before starting the worker.
 * The owner may store PAUSE, RECORD or terminal STOP in command. The worker
 * publishes acknowledged state and encoded samples (8,000 per second).
 *
 * Run with an exclusive audio lease and a new seekable temporary file.
 * The caller closes, syncs and publishes a successful, nonempty file after
 * joining the worker. Pause closes the microphone and excludes the pause
 * from the file and duration. The limit applies to recorded audio only. */
esp_err_t recorder_capture_wav(FILE *file, unsigned seconds, unsigned microphone_slot,
                               recorder_capture_control_t *control);
