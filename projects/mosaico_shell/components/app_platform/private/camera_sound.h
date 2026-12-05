#pragma once
#ifdef MOSAICO_CAMERA_HOST_TEST
#include "camera_host_test_types.h"
#else
#include "esp_codec_dev.h"
#endif
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    esp_codec_dev_handle_t speaker; /* Borrowed BSP singleton; never delete it. */
    int16_t *samples;
    bool opened;
} camera_sound_t;
int camera_sound_open(camera_sound_t *);
int camera_sound_play(camera_sound_t *);
int camera_sound_close(camera_sound_t *);
int alignment_sound_play(camera_sound_t *);
