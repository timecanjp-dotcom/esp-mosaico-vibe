#ifdef MOSAICO_AUDIO_HLS_HOST_TEST
#include "hls_host_types.h"
#else
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_crt_bundle.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/idf_additions.h"
#endif
#include "private/platform_audio_hls.h"
#include "private/platform_audio_hls_playlist.h"
#include "private/platform_audio_http.h"
#include <stdlib.h>

enum { HLS_MEDIA_SLOTS=3,HLS_FETCH_SLOTS=4,HLS_PRIME_SLOTS=3,HLS_FETCH_BYTES=65536,HLS_FETCH_STACK=12288,
       HLS_HTTP_TIMEOUT_MS=5000,HLS_BODY_IDLE_US=5000000,HLS_FETCH_ATTEMPTS=2 };
enum { FETCH_EMPTY,FETCH_WORKING,FETCH_READY,FETCH_FAILED };
typedef struct {
    struct audio_hls *owner;
    SemaphoreHandle_t work;
    atomic_uint phase;
    atomic_bool done;
    bool started,metadata;
    int error;
    unsigned used,offset;
    uint64_t sequence;
    esp_http_client_config_t config;
    char url[HLS_URL_BYTES];
    uint8_t data[HLS_FETCH_BYTES];
} hls_fetch_t;
struct audio_hls {
    const atomic_bool *cancel;
    atomic_bool stopping;
    audio_hls_playlist_t list;
    char playlist[HLS_PLAYLIST_BYTES+1],base[HLS_URL_BYTES];
    uint64_t last;
    int64_t refresh_at;
    unsigned next,produce,consume;
    bool initial,have_last,primed;
    hls_fetch_t fetch[HLS_FETCH_SLOTS];
};
static bool cancelled(audio_hls_t *s)
{return atomic_load(&s->stopping) || atomic_load(s->cancel);}
static int open_url(audio_hls_t *s,esp_http_client_handle_t client,const char *url,char *scratch,size_t size)
{
    if(strlen(url)>=size)return ESP_ERR_INVALID_SIZE;
    memmove(scratch,url,strlen(url)+1);
    for(unsigned attempt=0;attempt<3 && !cancelled(s);++attempt) {
        if(strncmp(scratch,"https://",8))return ESP_ERR_NOT_SUPPORTED;
        int result=esp_http_client_set_url(client,scratch);
        if(result==ESP_OK)result=esp_http_client_set_header(client,"Connection","keep-alive");
        if(result==ESP_OK)result=esp_http_client_set_timeout_ms(client,HLS_HTTP_TIMEOUT_MS);
        if(result==ESP_OK)result=esp_http_client_open(client,0);
        if(result!=ESP_OK) {
            ESP_LOGW("audio_hls","HTTP open failed: %d attempt:%u",result,attempt+1);
            esp_http_client_close(client);
            if(attempt==2)return result;
            continue;
        }
        struct timeval timeout={.tv_sec=HLS_HTTP_TIMEOUT_MS/1000};
        int socket=esp_http_client_get_socket(client);
        if(socket<0 || setsockopt(socket,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))!=0)return ESP_FAIL;
        int64_t length=esp_http_client_fetch_headers(client);
        if(length<0 && !esp_http_client_is_chunked_response(client)) {
            ESP_LOGW("audio_hls","HTTP headers failed: %lld attempt:%u",(long long)length,attempt+1);
            esp_http_client_close(client);continue;
        }
        int code=esp_http_client_get_status_code(client);
        if(code==200)return ESP_OK;
        if(code!=301 && code!=302 && code!=307 && code!=308) {
            ESP_LOGW("audio_hls","HTTP status=%d",code);return ESP_FAIL;
        }
        result=esp_http_client_set_redirection(client);
        if(result!=ESP_OK)return result;
        result=esp_http_client_get_url(client,scratch,(int)size);
        esp_http_client_close(client);
        if(result!=ESP_OK)return result;
    }
    return ESP_FAIL;
}
/* Each fetch task exclusively owns its client and buffer while WORKING.
 * Semaphore publication and atomic READY/EMPTY transfer ownership to/from IO. */
static void fetch_worker(void *context)
{
    hls_fetch_t *f=context;audio_hls_t *s=f->owner;
    esp_http_client_handle_t client=NULL;
    while(!cancelled(s)) {
        xSemaphoreTake(f->work,portMAX_DELAY);
        if(cancelled(s))break;
#ifndef MOSAICO_AUDIO_HLS_HOST_TEST
        /* The pinned DNS port dereferences the thread semaphore on allocation failure. */
        if(!sys_thread_sem_get()) {
            f->error=ESP_ERR_NO_MEM;
            atomic_store(&f->phase,FETCH_FAILED);
            continue;
        }
#endif
        if(!client) {
            memset(&f->config,0,sizeof(f->config));
            f->config.url=f->url;f->config.timeout_ms=HLS_HTTP_TIMEOUT_MS;f->config.buffer_size=4096;
            f->config.buffer_size_tx=1024;f->config.crt_bundle_attach=esp_crt_bundle_attach;
            client=esp_http_client_init(&f->config);
        }
        int result=ESP_ERR_NO_MEM;
        for(unsigned attempt=0;client && attempt<HLS_FETCH_ATTEMPTS && !cancelled(s);++attempt) {
            result=open_url(s,client,f->url,f->url,sizeof(f->url));
            f->used=0;
            unsigned capacity=f->metadata ? HLS_PLAYLIST_BYTES : HLS_FETCH_BYTES;
            while(result==ESP_OK && !cancelled(s)) {
                int n=platform_audio_http_read_bounded(client,f->data+f->used,(int)capacity-(int)f->used,s->cancel,HLS_BODY_IDLE_US);
                if(n<0){result=n;break;}
                if(!n) {
                    if(!esp_http_client_is_complete_data_received(client))result=ESP_FAIL;
                    break;
                }
                f->used+=(unsigned)n;
                if(f->used==capacity){result=ESP_ERR_INVALID_SIZE;break;}
            }
            if(result==ESP_OK || result==ESP_ERR_INVALID_SIZE || result==ESP_ERR_NOT_SUPPORTED)break;
            ESP_LOGW("audio_hls","Retry %s sequence=%llu error=%d",f->metadata ? "playlist" : "segment",(unsigned long long)f->sequence,result);
            esp_http_client_close(client);
        }
        if(result==ESP_OK && !f->used)result=ESP_FAIL;
        f->error=result;
        atomic_store(&f->phase,result==ESP_OK ? FETCH_READY : FETCH_FAILED);
    }
    if(client && esp_http_client_cleanup(client)!=ESP_OK)ESP_LOGE("audio_hls","HTTP cleanup failed");
    atomic_store(&f->done,true);
    vTaskDeleteWithCaps(NULL);
}
audio_hls_t *audio_hls_new(const char *url,const atomic_bool *cancel)
{
    if(!url || !cancel || strlen(url)>=HLS_URL_BYTES)return NULL;
    audio_hls_t *s=heap_caps_calloc(1,sizeof(*s),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!s)return NULL;
    strcpy(s->base,url);s->cancel=cancel;s->initial=true;atomic_init(&s->stopping,false);
    for(unsigned i=0;i<HLS_FETCH_SLOTS;++i) {
        hls_fetch_t *f=&s->fetch[i];f->owner=s;f->metadata=i==HLS_MEDIA_SLOTS;
        atomic_init(&f->phase,FETCH_EMPTY);atomic_init(&f->done,false);
        f->work=xSemaphoreCreateBinary();
        if(!f->work || xTaskCreateWithCaps(fetch_worker,"hls_fetch",HLS_FETCH_STACK,f,4,NULL,
                MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)!=pdPASS) {audio_hls_delete(s);return NULL;}
        f->started=true;
    }
    return s;
}
static int adopt_playlist(audio_hls_t *s,char *text)
{
    if(!audio_hls_parse(text,&s->list))return ESP_ERR_NOT_SUPPORTED;
    s->next=0;
    while(s->next<s->list.count && s->have_last && s->list.sequence+s->next<=s->last)++s->next;
    return ESP_OK;
}
static int initial_playlist(audio_hls_t *s,esp_http_client_handle_t client)
{
    s->initial=false;
    if(esp_http_client_get_url(client,s->base,sizeof(s->base))!=ESP_OK)return ESP_FAIL;
    size_t used=0;
    while(!cancelled(s)) {
        int n=platform_audio_http_read_bounded(client,s->playlist+used,HLS_PLAYLIST_BYTES-(int)used,s->cancel,HLS_BODY_IDLE_US);
        if(n<0)return n;
        if(!n)break;
        used+=(unsigned)n;if(used==HLS_PLAYLIST_BYTES)return ESP_ERR_INVALID_SIZE;
    }
    if(cancelled(s))return ESP_FAIL;
    if(!esp_http_client_is_complete_data_received(client))return ESP_FAIL;
    s->playlist[used]=0;
    return adopt_playlist(s,s->playlist);
}
static int schedule_cached(audio_hls_t *s)
{
    while(s->next<s->list.count) {
        hls_fetch_t *f=&s->fetch[s->produce];
        if(atomic_load(&f->phase)!=FETCH_EMPTY)break;
        if(!audio_hls_resolve(s->base,s->list.uri[s->next],f->url,sizeof(f->url)))return ESP_FAIL;
        f->sequence=s->list.sequence+s->next++;f->offset=0;
        s->last=f->sequence;s->have_last=true;
        atomic_store(&f->phase,FETCH_WORKING);
        if(xSemaphoreGive(f->work)!=pdTRUE)return ESP_FAIL;
        s->produce=(s->produce+1)%HLS_MEDIA_SLOTS;
    }
    return ESP_OK;
}
int audio_hls_read(audio_hls_t *s,esp_http_client_handle_t client,void *buffer,int bytes)
{
    if(!s || !buffer || bytes<=0)return ESP_FAIL;
    int64_t deadline=esp_timer_get_time()+20000000;
    while(!cancelled(s)) {
        if(s->initial) {
            int result=initial_playlist(s,client);
            if(result!=ESP_OK)return result>0 ? -result : result;
        }
        hls_fetch_t *meta=&s->fetch[HLS_MEDIA_SLOTS];
        unsigned metadata=atomic_load(&meta->phase);
        if(s->next==s->list.count && metadata==FETCH_READY) {
            meta->data[meta->used]=0;
            int result=adopt_playlist(s,(char *)meta->data);
            if(result!=ESP_OK)return result>0 ? -result : result;
            strcpy(s->base,meta->url);
            atomic_store(&meta->phase,FETCH_EMPTY);
        } else if(s->next==s->list.count && metadata==FETCH_FAILED)
            return meta->error>0 ? -meta->error : meta->error;
        if(schedule_cached(s)!=ESP_OK)return ESP_FAIL;
        if(atomic_load(&meta->phase)==FETCH_EMPTY && s->list.count-s->next<=HLS_MEDIA_SLOTS
            && esp_timer_get_time()>=s->refresh_at && !s->list.ended) {
            strcpy(meta->url,s->base);atomic_store(&meta->phase,FETCH_WORKING);
            if(xSemaphoreGive(meta->work)!=pdTRUE)return ESP_FAIL;
            s->refresh_at=esp_timer_get_time()+1000000;
        }
        hls_fetch_t *f=&s->fetch[s->consume];unsigned phase=atomic_load(&f->phase);
        if(!s->primed) {
            unsigned ready=0;
            for(unsigned i=0;i<HLS_MEDIA_SLOTS;++i)ready+=atomic_load(&s->fetch[i].phase)==FETCH_READY;
            s->primed=ready>=HLS_PRIME_SLOTS || (s->list.ended && ready>0);
        }
        if(phase==FETCH_READY && s->primed) {
            if(!f->offset)ESP_LOGI("audio_hls","Playing segment=%llu",(unsigned long long)f->sequence);
            unsigned n=f->used-f->offset;if(n>(unsigned)bytes)n=(unsigned)bytes;
            memcpy(buffer,f->data+f->offset,n);f->offset+=n;
            if(f->offset==f->used) {
                atomic_store(&f->phase,FETCH_EMPTY);s->consume=(s->consume+1)%HLS_MEDIA_SLOTS;
            }
            return (int)n;
        }
        if(phase==FETCH_FAILED) {
            ESP_LOGE("audio_hls","Segment fetch failed: %d",f->error);
            return f->error>0 ? -f->error : f->error;
        }
        if(esp_timer_get_time()>=deadline)return ESP_FAIL;
        if(s->list.ended && s->next==s->list.count && phase==FETCH_EMPTY)return ESP_FAIL;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return ESP_FAIL;
}
void audio_hls_delete(audio_hls_t *s)
{
    if(!s)return;
    atomic_store(&s->stopping,true);
    for(unsigned i=0;i<HLS_FETCH_SLOTS;++i)if(s->fetch[i].work)(void)xSemaphoreGive(s->fetch[i].work);
    for(unsigned i=0;i<HLS_FETCH_SLOTS;++i) {
        hls_fetch_t *f=&s->fetch[i];
        while(f->started && !atomic_load(&f->done))vTaskDelay(pdMS_TO_TICKS(20));
        if(f->work)vSemaphoreDelete(f->work);
    }
    free(s);
}
