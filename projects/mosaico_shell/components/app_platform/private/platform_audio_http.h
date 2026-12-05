#pragma once
#include <stdatomic.h>
#include <stdint.h>

/* Caller supplies the public HTTP/timer APIs. Body reads use short timeouts so
 * cancellation and partial live data do not wait for a full IO buffer. */
enum { AUDIO_BODY_TIMEOUT_MS=1000,AUDIO_BODY_IDLE_US=20000000 };
static inline int platform_audio_http_read_bounded(esp_http_client_handle_t client,void *buffer,int bytes,
                                            const atomic_bool *cancel,int64_t idle_us)
{
    if(esp_http_client_set_timeout_ms(client,AUDIO_BODY_TIMEOUT_MS)!=ESP_OK)return ESP_FAIL;
    /* The HTTP setter changes poll timeout, but an established TLS socket keeps
     * its connection-time SO_RCVTIMEO until it is explicitly updated. */
    int socket=esp_http_client_get_socket(client);
    struct timeval timeout={.tv_sec=AUDIO_BODY_TIMEOUT_MS/1000,
                            .tv_usec=(AUDIO_BODY_TIMEOUT_MS%1000)*1000};
    if(socket<0 || setsockopt(socket,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))!=0)return ESP_FAIL;
    int64_t deadline=esp_timer_get_time()+idle_us;
    while(!atomic_load(cancel)) {
        int result=esp_http_client_read(client,buffer,bytes);
        if(result!=-ESP_ERR_HTTP_EAGAIN)return result;
        if(esp_timer_get_time()>=deadline)return result;
    }
    return ESP_FAIL;
}
static inline int platform_audio_http_read(esp_http_client_handle_t client,void *buffer,int bytes,
                                    const atomic_bool *cancel)
{return platform_audio_http_read_bounded(client,buffer,bytes,cancel,AUDIO_BODY_IDLE_US);}
