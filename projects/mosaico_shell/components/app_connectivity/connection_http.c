#include "connection_internal.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <stdlib.h>
#include <string.h>

enum { HTTP_BODY_LIMIT=4096,HTTP_REPLY_LIMIT=16384,HTTP_COPY_LIMIT=512 };
struct app_http_client {
    SemaphoreHandle_t lock;
    TaskHandle_t task;
    atomic_bool cancel;
    bool active,done;
    uint32_t token;
    int error,status;
    unsigned post;
    size_t body_length,reply_length;
    char url[256],content_type[64];
    uint8_t *body,*reply;
    int64_t deadline;
    esp_http_client_config_t config;
};
static bool interrupted(app_http_client_t *h)
{
    return atomic_load(&h->cancel) || esp_timer_get_time()>h->deadline;
}
static void worker(void *argument)
{
    app_http_client_t *h=argument;
    for(;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        h->deadline=esp_timer_get_time()+8000000;
        memset(&h->config,0,sizeof(h->config));
        h->config.url=h->url;h->config.timeout_ms=3000;
        h->config.crt_bundle_attach=esp_crt_bundle_attach;
        h->config.disable_auto_redirect=true;h->config.buffer_size=512;h->config.buffer_size_tx=512;
        esp_http_client_handle_t client=esp_http_client_init(&h->config);
        int error=client ? ESP_OK : ESP_ERR_NO_MEM;
        if(client) {
            error=esp_http_client_set_method(client,h->post ? HTTP_METHOD_POST : HTTP_METHOD_GET);
            if(error==ESP_OK)error=esp_http_client_set_header(client,"Accept-Encoding","identity");
            if(error==ESP_OK && h->post)error=esp_http_client_set_header(client,"Content-Type",h->content_type);
            if(error==ESP_OK)error=esp_http_client_open(client,h->post ? (int)h->body_length : 0);
            size_t written=0;
            while(error==ESP_OK && written<h->body_length) {
                if(interrupted(h)) {error=ESP_ERR_TIMEOUT;break;}
                int count=esp_http_client_write(client,(const char*)h->body+written,(int)(h->body_length-written));
                if(count<=0) {error=ESP_FAIL;break;}
                written+=(size_t)count;
            }
            if(error==ESP_OK && esp_http_client_fetch_headers(client)<0)error=ESP_FAIL;
            while(error==ESP_OK) {
                if(interrupted(h)) {error=ESP_ERR_TIMEOUT;break;}
                uint8_t extra;
                bool full=h->reply_length==HTTP_REPLY_LIMIT;
                size_t room=HTTP_REPLY_LIMIT-h->reply_length;if(room>512)room=512;
                int count=esp_http_client_read(client,full ? (char*)&extra : (char*)h->reply+h->reply_length,
                    full ? 1 : (int)room);
                if(count<0) {error=ESP_FAIL;break;}
                if(!count) {
                    if(!esp_http_client_is_complete_data_received(client))error=ESP_FAIL;
                    break;
                }
                if(full) {error=ESP_ERR_INVALID_SIZE;break;}
                h->reply_length+=(size_t)count;
            }
            h->status=esp_http_client_get_status_code(client);
            esp_err_t cleanup=esp_http_client_cleanup(client);
            if(error==ESP_OK)error=cleanup;
        }
        if(atomic_load(&h->cancel))error=ESP_ERR_INVALID_STATE;
        xSemaphoreTake(h->lock,portMAX_DELAY);
        h->error=error;h->done=true;
        xSemaphoreGive(h->lock);
    }
}
static esp_err_t create_client(app_connectivity_t *s)
{
    if(s->http)return ESP_OK;
    app_http_client_t *h=calloc(1,sizeof(*h));if(!h)return ESP_ERR_NO_MEM;
    atomic_init(&h->cancel,false);
    h->lock=xSemaphoreCreateMutex();
    h->body=heap_caps_malloc(HTTP_BODY_LIMIT,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    h->reply=heap_caps_malloc(HTTP_REPLY_LIMIT,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!h->lock || !h->body || !h->reply || xTaskCreate(worker,"system_http",8192,h,3,&h->task)!=pdPASS) {
        if(h->lock)vSemaphoreDelete(h->lock);
        free(h->body);free(h->reply);free(h);return ESP_ERR_NO_MEM;
    }
    s->http=h;return ESP_OK;
}
int connection_http_start(void *context,const char *url,unsigned post,const char *content_type,
                          const uint8_t *body,size_t length,uint32_t *token)
{
    app_connectivity_t *s=context;
    if(!s || !url || !token || post>1 || length>HTTP_BODY_LIMIT || (length && !body) ||
            (!post && length) || strlen(url)>=256 || strchr(url,'\r') || strchr(url,'\n') ||
            (strncmp(url,"http://",7) && strncmp(url,"https://",8)))return MOSAICO_ERROR;
    if(content_type && (strlen(content_type)>=64 || strchr(content_type,'\r') || strchr(content_type,'\n')))return MOSAICO_ERROR;
    if(s->snapshot.wifi.state!=MOSAICO_WIFI_IP_READY)return MOSAICO_BUSY;
    if(create_client(s)!=ESP_OK)return MOSAICO_ERROR;
    app_http_client_t *h=s->http;
    if(xSemaphoreTake(h->lock,0)!=pdTRUE)return MOSAICO_BUSY;
    if(h->active) { xSemaphoreGive(h->lock);return MOSAICO_BUSY; }
    if(h->token==UINT32_MAX) { xSemaphoreGive(h->lock);return MOSAICO_ERROR; }
    ++h->token;h->active=true;h->done=false;h->post=post;h->body_length=length;
    h->reply_length=0;h->error=0;h->status=0;
    strcpy(h->url,url);strcpy(h->content_type,content_type ? content_type : "application/json");
    if(length)memcpy(h->body,body,length);
    atomic_store(&h->cancel,false);*token=h->token;
    xSemaphoreGive(h->lock);xTaskNotifyGive(h->task);return MOSAICO_OK;
}
int connection_http_read(void *context,uint32_t token,size_t offset,uint8_t *out,size_t capacity,
                         size_t *copied,mosaico_http_result_t *result)
{
    app_connectivity_t *s=context;
    if(!s || !s->http || !copied || !result || capacity>HTTP_COPY_LIMIT || (capacity && !out))return MOSAICO_ERROR;
    *copied=0;app_http_client_t *h=s->http;
    if(xSemaphoreTake(h->lock,0)!=pdTRUE)return MOSAICO_BUSY;
    if(!h->active || h->token!=token) { xSemaphoreGive(h->lock);return MOSAICO_ERROR; }
    *result=(mosaico_http_result_t){0};
    if(!h->done) { xSemaphoreGive(h->lock);return MOSAICO_BUSY; }
    *result=(mosaico_http_result_t){.transport_error=h->error,.http_status=h->status,.total=h->reply_length,.done=true};
    if(offset>h->reply_length) { xSemaphoreGive(h->lock);return MOSAICO_ERROR; }
    size_t count=h->reply_length-offset;if(count>capacity)count=capacity;
    if(count)memcpy(out,h->reply+offset,count);
    *copied=count;
    xSemaphoreGive(h->lock);return MOSAICO_OK;
}
int connection_http_finish(void *context,uint32_t token)
{
    app_connectivity_t *s=context;if(!s || !s->http)return MOSAICO_ERROR;
    app_http_client_t *h=s->http;
    if(xSemaphoreTake(h->lock,0)!=pdTRUE)return MOSAICO_BUSY;
    if(!h->active || h->token!=token) {xSemaphoreGive(h->lock);return MOSAICO_ERROR;}
    if(!h->done) {xSemaphoreGive(h->lock);return MOSAICO_BUSY;}
    memset(h->body,0,h->body_length);memset(h->url,0,sizeof(h->url));
    h->active=false;h->body_length=0;h->reply_length=0;
    xSemaphoreGive(h->lock);return MOSAICO_OK;
}
int app_connectivity_client_close(app_connectivity_t *s)
{
    if(!s || !s->http)return MOSAICO_OK;
    app_http_client_t *h=s->http;
    if(xSemaphoreTake(h->lock,0)!=pdTRUE)return MOSAICO_BUSY;
    if(!h->active) {xSemaphoreGive(h->lock);return MOSAICO_OK;}
    atomic_store(&h->cancel,true);
    bool done=h->done;uint32_t token=h->token;
    xSemaphoreGive(h->lock);
    return done ? connection_http_finish(s,token) : MOSAICO_BUSY;
}
