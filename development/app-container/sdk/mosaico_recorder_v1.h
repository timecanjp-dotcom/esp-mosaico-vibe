#pragma once

#include <stddef.h>
#include <stdint.h>

#define MOSAICO_RECORDER_ABI 1u

enum {
    MOSAICO_RECORDER_IDLE,
    MOSAICO_RECORDER_STARTING,
    MOSAICO_RECORDER_RECORDING,
    MOSAICO_RECORDER_PAUSED,
    MOSAICO_RECORDER_PLAYING,
    MOSAICO_RECORDER_FINISHED,
    MOSAICO_RECORDER_ERROR
};

typedef struct {
    uint32_t state;
    uint32_t position_ms;
    uint32_t duration_ms;
    uint32_t recordings;
} mosaico_recorder_status;

typedef struct {
    uint32_t id;
    uint32_t duration_ms;
    uint32_t bytes;
} mosaico_recording;

/* Foreground owner task only. Capture and playback share one worker slot.
 * Platform close requests stop, preserves a successful recording and returns BUSY
 * until the worker has released all resources. Catalog indices are newest first. */
typedef struct mosaico_recorder_v1 {
    uint32_t abi, size;
    void *context;
    int (*status)(void *, mosaico_recorder_status *);
    int (*record)(void *);
    int (*pause)(void *, uint32_t paused);
    int (*stop)(void *);
    int (*entry)(void *, uint32_t index, mosaico_recording *);
    int (*play)(void *, uint32_t id);
    int (*progress)(void *, uint16_t bind, uint32_t percent);
    /* Share one selected recording. The six-digit code is session-specific. */
    int (*share)(void *, uint32_t id, uint32_t *code);
    int (*unshare)(void *);
    /* Update a playback subtitle bind only when the visible span changes. */
    int (*caption)(void *, uint16_t bind, uint32_t position_ms);
    /* Optional timestamp name without .wav. Legacy recordings return an error. */
    int (*timestamp_name)(void *, uint32_t index, char *out, size_t capacity);
    /* Optional permanent removal by catalog ID. Returns BUSY while audio or sharing owns the file. */
    int (*remove)(void *, uint32_t id);
    /* Optional storage budget. Returns the active capture limit or estimates a new recording. */
    int (*recording_limit_ms)(void *, uint32_t *limit);
} mosaico_recorder_v1;
