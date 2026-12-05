#pragma once
#include <stdint.h>
#define MOSAICO_AUDIO_ABI 1u
enum { MOSAICO_AUDIO_FORMAT_MP3=1u,MOSAICO_AUDIO_FORMAT_HLS_AAC_TS=2u };
enum { MOSAICO_AUDIO_IDLE, MOSAICO_AUDIO_CONNECTING, MOSAICO_AUDIO_PLAYING,
       MOSAICO_AUDIO_ERROR, MOSAICO_AUDIO_STOPPING };
enum { MOSAICO_AUDIO_OUTPUT_UNKNOWN, MOSAICO_AUDIO_OUTPUT_SPEAKER, MOSAICO_AUDIO_OUTPUT_HEADPHONES };
typedef struct { uint32_t state,volume,sample_rate,channels; int32_t error; uint32_t pcm_bytes; } mosaico_audio_status_v1;
/* Owner-task calls only. open copies a bounded HTTPS URL. The host owns
 * networking, decoder, workers and codec; no callback enters ELF code.
 * close is retryable: BUSY retains every resource until workers have joined.
 * Volume is 0..100. Closing never disconnects or erases system Wi-Fi. */
typedef struct mosaico_audio_v1 {
    uint32_t abi,size;
    void *context;
    int (*open)(void *,const char *url,uint32_t volume);
    int (*status)(void *,mosaico_audio_status_v1 *);
    int (*volume)(void *,uint32_t volume);
    int (*close)(void *);
    /* Optional tail: size-check before use. Older hosts support MP3 only. */
    uint32_t supported_formats;
    /* Optional tail, for the active stream or the route of the next playback. */
    uint32_t (*output_route)(void *);
} mosaico_audio_v1;
