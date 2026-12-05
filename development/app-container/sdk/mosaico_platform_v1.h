#pragma once
#include <stddef.h>
#include <stdint.h>
enum { MOSAICO_PLATFORM_ABI=1, MOSAICO_INPUT_CLICK=1, MOSAICO_INPUT_DOUBLE_CLICK=2 };
typedef struct { uint32_t decode_us, scale_us, submit_us; } mosaico_image_timing;
/* Generic, host-owned device services. Every function is called on the app
 * owner task; callbacks into ELF code on other tasks are deliberately absent.
 * Strings are copied. Upload bytes are leased until release_upload. close may
 * return BUSY while draining: keep ELF/context and call again, never force free.
 * Time is monotonic microseconds. Error codes use the lifecycle ABI constants. */
struct mosaico_recorder_v1;
struct mosaico_acceleration;

typedef struct mosaico_platform_v1 {
    uint32_t abi, size;
    void *context;
    /* Container systems can supply the shared hotspot regardless of these legacy arguments. */
    int (*open_ap)(void *,const char *ssid,const char *password,unsigned channel);
    int (*open_http)(void *,unsigned port,const char *post_path,const char *mime,
                     const char *info_path,const char *response_header,size_t max_bytes);
    int (*set_info)(void *,const char *json,const char *scale);
    int (*take_upload)(void *,const uint8_t **bytes,size_t *size);
    int (*release_upload)(void *,const uint8_t *bytes);
    int (*present_jpeg)(void *,const uint8_t *bytes,size_t size,mosaico_image_timing *timing);
    uint32_t (*input_events)(void *);
    int (*consumer_key)(void *,uint16_t usage);
    uint64_t (*time_us)(void *);
    int (*close)(void *);
    /* Optional tail: check offsetof + field size before accessing. */
    const struct mosaico_media_v1 *media;
    /* Optional independently packaged scene service; old offsets unchanged. */
    const struct mosaico_ui_v1 *ui;
    /* Optional continuous MP3 playback service; check size before access. */
    const struct mosaico_audio_v1 *audio;
    const struct mosaico_recorder_v1 *recorder;
    const struct mosaico_radio_v1 *radio;
    const struct mosaico_motion_camera_v1 *motion_camera;
    /* Read the resident IMU snapshot without new I/O. BUSY: no fresh sample. */
    int (*acceleration)(void *,struct mosaico_acceleration *);
    /* Optional local alignment cue for the foreground level App. Owner task only. */
    int (*alignment_chime)(void *);
} mosaico_platform_v1;
