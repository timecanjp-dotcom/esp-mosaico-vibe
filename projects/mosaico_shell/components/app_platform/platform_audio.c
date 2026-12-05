#include "platform_internal.h"
#include "mosaico_app_v2.h"
#include "esp_audio_simple_player.h"
#include "esp_audio_simple_player_advance.h"
#include "esp_gmf_io_http.h"
#include "esp_http_client.h"
#include "esp_codec_dev.h"
#include "bsp/esp_mosaico.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "lwip/sys.h"
#include "private/platform_audio_http.h"
#include "private/platform_audio_hls.h"
#include "esp_gmf_audio_dec.h"
#include "freertos/idf_additions.h"
#include <stdlib.h>
#include <string.h>
#ifdef CONFIG_BT_A2DP_ENABLE
#include "app_headphones.h"
#endif

enum { AUDIO_URL_BYTES=256,AUDIO_WORKER_STACK=4096,AUDIO_PLAYER_STACK=12288,
       AUDIO_HTTP_TIMEOUT_MS=15000 };
struct platform_audio {
    char url[AUDIO_URL_BYTES];
    esp_asp_handle_t player;
    audio_hls_t *hls;
    esp_gmf_io_handle_t input; /* Borrowed until player destruction joins IO. */
    esp_codec_dev_handle_t speaker;
#ifdef CONFIG_BT_A2DP_ENABLE
    app_headphones_pcm_t headphones;
    bool use_headphones;
#endif
    SemaphoreHandle_t codec_lock;
    atomic_bool cancel,done;
    atomic_uint state,volume,rate,channels,pcm_bytes,http_bytes,route;
    atomic_int error;
    bool codec_open,http_described;
};
static void failed(platform_audio_t *s,int error)
{
    atomic_store(&s->error,error);atomic_store(&s->state,MOSAICO_AUDIO_ERROR);
    atomic_store(&s->cancel,true);
    ESP_LOGE("audio_stream","Playback failed: %d",error);
}
static int output(uint8_t *data,int bytes,void *context)
{
    platform_audio_t *s=context;
    if(!data || bytes<=0 || atomic_load(&s->cancel))return ESP_GMF_ERR_FAIL;
    xSemaphoreTake(s->codec_lock,portMAX_DELAY);
    int result;
#ifdef CONFIG_BT_A2DP_ENABLE
    if(s->use_headphones) {
        result=app_headphones_write(&s->headphones,data,(size_t)bytes,atomic_load(&s->rate),
                                    atomic_load(&s->channels),atomic_load(&s->volume));
    } else
#endif
    {
        result=s->codec_open ? esp_codec_dev_write(s->speaker,data,bytes) : ESP_FAIL;
    }
    xSemaphoreGive(s->codec_lock);
    if(result!=ESP_CODEC_DEV_OK){failed(s,result);return ESP_GMF_ERR_FAIL;}
    unsigned previous=atomic_fetch_add(&s->pcm_bytes,(unsigned)bytes);
    atomic_store(&s->state,MOSAICO_AUDIO_PLAYING);
    if(!previous)ESP_LOGI("audio_stream","PCM started: rate=%u channels=%u",atomic_load(&s->rate),atomic_load(&s->channels));
    return ESP_GMF_ERR_OK;
}
static int event(esp_asp_event_pkt_t *packet,void *context)
{
    platform_audio_t *s=context;
    if(!packet || !packet->payload)return ESP_GMF_ERR_FAIL;
    if(packet->type==ESP_ASP_EVENT_TYPE_MUSIC_INFO) {
        if(packet->payload_size!=sizeof(esp_asp_music_info_t))return ESP_GMF_ERR_FAIL;
        esp_asp_music_info_t info;memcpy(&info,packet->payload,sizeof(info));
        if(info.bits!=16 || info.channels<1 || info.channels>2 || info.sample_rate<8000 || info.sample_rate>48000) {
            failed(s,ESP_ERR_NOT_SUPPORTED);return ESP_GMF_ERR_FAIL;
        }
#ifdef CONFIG_BT_A2DP_ENABLE
        if(s->use_headphones) {
            atomic_store(&s->rate,(unsigned)info.sample_rate);
            atomic_store(&s->channels,info.channels);
            return ESP_GMF_ERR_OK;
        }
#endif
        xSemaphoreTake(s->codec_lock,portMAX_DELAY);
        int result=ESP_CODEC_DEV_OK;
        if(s->codec_open) {
            result=esp_codec_dev_close(s->speaker);
            if(result==ESP_CODEC_DEV_OK)s->codec_open=false;
        }
        if(result==ESP_CODEC_DEV_OK) {
            esp_codec_dev_sample_info_t sample={.sample_rate=info.sample_rate,.bits_per_sample=info.bits,.channel=info.channels};
            result=esp_codec_dev_open(s->speaker,&sample);
            s->codec_open=result==ESP_CODEC_DEV_OK;
        }
        if(result==ESP_CODEC_DEV_OK)result=esp_codec_dev_set_out_vol(s->speaker,(int)atomic_load(&s->volume));
        if(result==ESP_CODEC_DEV_OK)result=esp_codec_dev_set_out_mute(s->speaker,false);
        xSemaphoreGive(s->codec_lock);
        if(result!=ESP_CODEC_DEV_OK){failed(s,result);return ESP_GMF_ERR_FAIL;}
        atomic_store(&s->rate,(unsigned)info.sample_rate);atomic_store(&s->channels,info.channels);
    } else if(packet->type==ESP_ASP_EVENT_TYPE_STATE && packet->payload_size==sizeof(esp_asp_state_t)) {
        esp_asp_state_t state;memcpy(&state,packet->payload,sizeof(state));
        if(state==ESP_ASP_STATE_ERROR || (state==ESP_ASP_STATE_FINISHED && !atomic_load(&s->cancel)))failed(s,ESP_FAIL);
    }
    return ESP_GMF_ERR_OK;
}
static int http_event(http_stream_event_msg_t *message)
{
    platform_audio_t *s=message->user_data;
    if(!s || atomic_load(&s->cancel))return ESP_GMF_ERR_FAIL;
    if(message->event_id==HTTP_STREAM_PRE_REQUEST) {
        s->http_described=false;
        if(!sys_thread_sem_get()) {
            failed(s,ESP_ERR_NO_MEM);
            return ESP_ERR_NO_MEM;
        }
        int result=esp_http_client_set_header(message->http_client,"Accept-Encoding","identity");
        if(result==ESP_OK && s->hls)result=esp_http_client_set_header(message->http_client,"Connection","keep-alive");
        return result==ESP_OK ? esp_http_client_set_timeout_ms(message->http_client,AUDIO_HTTP_TIMEOUT_MS) : result;
    }
    if(message->event_id==HTTP_STREAM_ON_RESPONSE) {
        if(!s->http_described) {
            if(s->hls && esp_gmf_io_set_size(s->input,0)!=ESP_GMF_ERR_OK)return ESP_GMF_ERR_FAIL;
            struct sockaddr_in peer;socklen_t size=sizeof(peer);
            if(getpeername(esp_http_client_get_socket(message->http_client),(struct sockaddr *)&peer,&size)==0
                && peer.sin_family==AF_INET) {
                char address[16];
                if(inet_ntop(AF_INET,&peer.sin_addr,address,sizeof(address)))
                    ESP_LOGI("audio_stream","HTTPS peer=%s chunked=%u",address,esp_http_client_is_chunked_response(message->http_client));
            }
            s->http_described=true;
        }
        /* GMF reconnects on EAGAIN, which loses the live MP3 frame sequence. */
        int result=s->hls ? audio_hls_read(s->hls,message->http_client,message->buffer,message->buffer_len)
            : platform_audio_http_read(message->http_client,message->buffer,message->buffer_len,&s->cancel);
        if(result>0)atomic_fetch_add(&s->http_bytes,(unsigned)result);
        else if(result<0 && !atomic_load(&s->cancel))failed(s,result);
        return result;
    }
    return ESP_GMF_ERR_OK;
}
static int prepare(esp_asp_handle_t player,void *context)
{
    platform_audio_t *s=context;
    esp_gmf_pipeline_handle_t pipe=NULL;esp_gmf_io_handle_t input=NULL;
    int result=esp_audio_simple_player_get_pipeline(player,&pipe);
    if(result==ESP_GMF_ERR_OK)result=esp_gmf_pipeline_get_in(pipe,&input);
    if(result==ESP_GMF_ERR_OK)s->input=input;
    if(result==ESP_GMF_ERR_OK) {
        /* Public GMF config accessor, before any pipeline task starts. The
         * callback context is retained until player destruction has joined IO. */
        http_io_cfg_t *config=OBJ_GET_CFG(input);
        if(!config)return ESP_GMF_ERR_INVALID_STATE;
        config->user_data=context;
    }
    if(result==ESP_GMF_ERR_OK)result=esp_gmf_io_http_set_event_callback(input,http_event);
    if(result==ESP_GMF_ERR_OK && s->hls) {
        esp_gmf_element_handle_t decoder=NULL;
        result=esp_gmf_pipeline_get_el_by_name(pipe,"aud_dec",&decoder);
        esp_audio_simple_dec_cfg_t config={.dec_type=ESP_AUDIO_SIMPLE_DEC_TYPE_TS};
        if(result==ESP_GMF_ERR_OK)result=esp_gmf_audio_dec_reconfig(decoder,&config);
    }
    return result;
}
static void worker(void *context)
{
    platform_audio_t *s=context;
    esp_asp_cfg_t config={.out={.cb=output,.user_ctx=s},.task_prio=5,
        .task_stack=AUDIO_PLAYER_STACK,.task_core=0,.task_stack_in_ext=true,.prev=prepare,.prev_ctx=s};
    /* The BSP codec/I2S singleton remains system-owned; only its open lease ends. */
    size_t end=strcspn(s->url,"?#");
    bool hls=end>=5 && !memcmp(s->url+end-5,".m3u8",5);
    if(hls)s->hls=audio_hls_new(s->url,&s->cancel);
    int result=hls && !s->hls ? ESP_ERR_NO_MEM : ESP_OK;
    bool use_speaker=true;
#ifdef CONFIG_BT_A2DP_ENABLE
    if(result==ESP_OK && !atomic_load(&s->cancel)) {
        int route=app_headphones_open(&s->headphones);
        s->use_headphones=route==ESP_OK;
        use_speaker=route==ESP_ERR_NOT_FOUND;
        if(!use_speaker)result=route;
    }
#endif
    if(result==ESP_OK && use_speaker) {
        s->speaker=bsp_audio_codec_speaker_init();
        if(!s->speaker)result=ESP_FAIL;
    }
    if(result==ESP_OK)atomic_store(&s->route,use_speaker ? MOSAICO_AUDIO_OUTPUT_SPEAKER : MOSAICO_AUDIO_OUTPUT_HEADPHONES);
    if(result==ESP_OK)result=esp_audio_simple_player_new(&config,&s->player);
    if(result==ESP_GMF_ERR_OK)result=esp_audio_simple_player_set_event(s->player,event,s);
    if(result==ESP_GMF_ERR_OK && !atomic_load(&s->cancel))result=esp_audio_simple_player_run(s->player,s->url,NULL);
    if(result!=ESP_GMF_ERR_OK)failed(s,result);
    unsigned applied=atomic_load(&s->volume);
    int64_t report_at=esp_timer_get_time()+5000000;
    while(!atomic_load(&s->cancel)) {
        if(esp_timer_get_time()>=report_at) {
            ESP_LOGI("audio_stream","Progress: http_bytes=%u pcm_bytes=%u rate=%u",atomic_load(&s->http_bytes),atomic_load(&s->pcm_bytes),atomic_load(&s->rate));
            report_at=esp_timer_get_time()+5000000;
        }
        unsigned volume=atomic_load(&s->volume);
        if(volume!=applied) {
            xSemaphoreTake(s->codec_lock,portMAX_DELAY);
            result=s->codec_open ? esp_codec_dev_set_out_vol(s->speaker,(int)volume) : ESP_CODEC_DEV_OK;
            xSemaphoreGive(s->codec_lock);
            if(result!=ESP_CODEC_DEV_OK)failed(s,result);
            applied=volume;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if(s->player) {
        esp_gmf_pipeline_handle_t pipe=NULL;esp_gmf_io_handle_t input=NULL;
        if(esp_audio_simple_player_get_pipeline(s->player,&pipe)==ESP_GMF_ERR_OK && pipe
            && esp_gmf_pipeline_get_in(pipe,&input)==ESP_GMF_ERR_OK && input)
            (void)esp_gmf_io_abort(input);
        /* destroy joins the player's pipeline and HTTP tasks; keep context on a
         * failed join rather than freeing memory still owned by callbacks. */
        while(esp_audio_simple_player_destroy(s->player)!=ESP_GMF_ERR_OK)vTaskDelay(pdMS_TO_TICKS(20));
        s->player=NULL;
    }
    audio_hls_delete(s->hls);s->hls=NULL;
#ifdef CONFIG_BT_A2DP_ENABLE
    if(s->use_headphones)app_headphones_close(false);
#endif
    if(s->codec_open) {
        while(esp_codec_dev_close(s->speaker)!=ESP_CODEC_DEV_OK)vTaskDelay(pdMS_TO_TICKS(20));
        s->codec_open=false;
    }
    ESP_LOGI("audio_stream","Closed: pcm_bytes=%u",atomic_load(&s->pcm_bytes));
    atomic_store(&s->done,true);
    vTaskDeleteWithCaps(NULL);
}
static int open_audio(void *context,const char *url,uint32_t volume)
{
    app_platform_t *p=context;
    if(p->audio || p->camera || p->photo_share || p->photo_review || p->closing)
        return platform_error(p,"audio session busy",ESP_ERR_INVALID_STATE);
    if(!url || volume>100 || strnlen(url,AUDIO_URL_BYTES)>=AUDIO_URL_BYTES
        || strncmp(url,"https://",8) || !url[8] || !strchr(url+8,'/'))
        return platform_error(p,"audio URL/volume",ESP_ERR_INVALID_ARG);
    for(const unsigned char *c=(const unsigned char *)url;*c;++c)
        if(*c<=32 || *c>=127)return platform_error(p,"audio URL characters",ESP_ERR_INVALID_ARG);
    mosaico_connection_snapshot_t *connection=calloc(1,sizeof(*connection));
    if(!connection)return platform_error(p,"audio Wi-Fi snapshot allocation",ESP_ERR_NO_MEM);
    if(p->connectivity)app_connectivity_snapshot(p->connectivity,connection);
    bool connected=connection->wifi.state==MOSAICO_WIFI_IP_READY;free(connection);
    if(!connected)return platform_error(p,"audio Wi-Fi IP not ready",ESP_ERR_INVALID_STATE);
    platform_audio_t *s=calloc(1,sizeof(*s));if(!s)return platform_error(p,"audio context allocation",ESP_ERR_NO_MEM);
    s->codec_lock=xSemaphoreCreateMutex();
    if(!s->codec_lock){free(s);return platform_error(p,"audio codec mutex",ESP_ERR_NO_MEM);}
    strcpy(s->url,url);
    atomic_init(&s->cancel,false);atomic_init(&s->done,false);
    atomic_init(&s->state,MOSAICO_AUDIO_CONNECTING);atomic_init(&s->volume,volume);
    atomic_init(&s->route,MOSAICO_AUDIO_OUTPUT_UNKNOWN);
    atomic_init(&s->rate,0);atomic_init(&s->channels,0);atomic_init(&s->pcm_bytes,0);atomic_init(&s->http_bytes,0);atomic_init(&s->error,0);
    p->audio=s;
    if(xTaskCreateWithCaps(worker,"app_audio",AUDIO_WORKER_STACK,s,4,NULL,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)!=pdPASS) {
        p->audio=NULL;vSemaphoreDelete(s->codec_lock);free(s);return platform_error(p,"audio worker allocation",ESP_ERR_NO_MEM);
    }
    ESP_LOGI("audio_stream","Open accepted: http_timeout_ms=%u",AUDIO_HTTP_TIMEOUT_MS);
    return MOSAICO_OK;
}
static int status(void *context,mosaico_audio_status_v1 *out)
{
    app_platform_t *p=context;platform_audio_t *s=p->audio;
    if(!out)return MOSAICO_ERROR;
    *out=(mosaico_audio_status_v1){0};
    if(s)*out=(mosaico_audio_status_v1){.state=atomic_load(&s->state),.volume=atomic_load(&s->volume),
        .sample_rate=atomic_load(&s->rate),.channels=atomic_load(&s->channels),
        .error=atomic_load(&s->error),.pcm_bytes=atomic_load(&s->pcm_bytes)};
    return MOSAICO_OK;
}
static int volume(void *context,uint32_t value)
{
    app_platform_t *p=context;if(value>100 || !p->audio)return MOSAICO_ERROR;
    atomic_store(&p->audio->volume,value);return MOSAICO_OK;
}
static uint32_t output_route(void *context)
{
    app_platform_t *p=context;
    unsigned route=p->audio ? atomic_load(&p->audio->route) : MOSAICO_AUDIO_OUTPUT_UNKNOWN;
    if(route!=MOSAICO_AUDIO_OUTPUT_UNKNOWN)return route;
#ifdef CONFIG_BT_A2DP_ENABLE
    if(app_headphones_connected())return MOSAICO_AUDIO_OUTPUT_HEADPHONES;
#endif
    return MOSAICO_AUDIO_OUTPUT_SPEAKER;
}
int platform_audio_close(void *context)
{
    app_platform_t *p=context;platform_audio_t *s=p->audio;if(!s)return MOSAICO_OK;
    atomic_store(&s->cancel,true);
    if(!atomic_load(&s->done)){atomic_store(&s->state,MOSAICO_AUDIO_STOPPING);return MOSAICO_BUSY;}
    vSemaphoreDelete(s->codec_lock);free(s);p->audio=NULL;return MOSAICO_OK;
}
void platform_audio_services(app_platform_t *p)
{
    p->audio_service=(mosaico_audio_v1){.abi=MOSAICO_AUDIO_ABI,.size=sizeof(p->audio_service),.context=p,
        .open=open_audio,.status=status,.volume=volume,.close=platform_audio_close,
        .supported_formats=MOSAICO_AUDIO_FORMAT_MP3
#if defined(CONFIG_AUDIO_DECODER_AAC_SUPPORT) && defined(CONFIG_AUDIO_SIMPLE_DEC_TS_SUPPORT)
            |MOSAICO_AUDIO_FORMAT_HLS_AAC_TS
#endif
        ,.output_route=output_route
    };
}
