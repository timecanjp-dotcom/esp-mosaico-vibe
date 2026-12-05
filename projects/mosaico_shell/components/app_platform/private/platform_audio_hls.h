#pragma once
#include <stdatomic.h>
#ifndef MOSAICO_AUDIO_HLS_HOST_TEST
#include "esp_http_client.h"
#endif
typedef struct audio_hls audio_hls_t;
audio_hls_t *audio_hls_new(const char *url,const atomic_bool *cancel);
/* Called only by GMF's HTTP owner. Client lifetime remains with GMF. */
int audio_hls_read(audio_hls_t *state,esp_http_client_handle_t client,void *buffer,int bytes);
void audio_hls_delete(audio_hls_t *state);
