#include "connection_internal.h"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
static void (*task)(void *);
static void *task_context;
static jmp_buf finished;
static unsigned notifications;
static size_t response_size,response_offset,request_bytes;
static bool complete=true;
static char request[4096];
SemaphoreHandle_t xSemaphoreCreateMutex(void){return malloc(1);}
int xSemaphoreTake(SemaphoreHandle_t s,int timeout){(void)s;(void)timeout;return 1;}
void xSemaphoreGive(SemaphoreHandle_t s){(void)s;}
void vSemaphoreDelete(SemaphoreHandle_t s){free(s);}
int xTaskCreate(void (*fn)(void *),const char *name,int stack,void *arg,int priority,TaskHandle_t *out)
{(void)name;(void)stack;(void)priority;task=fn;task_context=arg;*out=arg;return pdPASS;}
void xTaskNotifyGive(TaskHandle_t t){(void)t;notifications=1;}
void ulTaskNotifyTake(int clear,int timeout){(void)clear;(void)timeout;if(!notifications)longjmp(finished,1);--notifications;}
void *heap_caps_malloc(size_t n,unsigned caps){(void)caps;return malloc(n);}
int64_t esp_timer_get_time(void){return 0;}
void esp_crt_bundle_attach(void){}
void *esp_http_client_init(const esp_http_client_config_t *config)
{assert(config->crt_bundle_attach==esp_crt_bundle_attach && config->disable_auto_redirect);response_offset=0;request_bytes=0;return (void*)config;}
int esp_http_client_set_method(void *c,int m){(void)c;(void)m;return 0;}
int esp_http_client_set_header(void *c,const char *k,const char *v){(void)c;(void)k;(void)v;return 0;}
int esp_http_client_open(void *c,int n){(void)c;(void)n;return 0;}
int esp_http_client_write(void *c,const char *b,int n)
{(void)c;if(n>17)n=17;memcpy(request+request_bytes,b,(size_t)n);request_bytes+=(size_t)n;return n;}
int64_t esp_http_client_fetch_headers(void *c){(void)c;return (int64_t)response_size;}
int esp_http_client_read(void *c,char *b,int n)
{(void)c;size_t left=response_size-response_offset;if((size_t)n>left)n=(int)left;memset(b,'X',(size_t)n);response_offset+=(size_t)n;return n;}
bool esp_http_client_is_complete_data_received(void *c){(void)c;return complete;}
int esp_http_client_get_status_code(void *c){(void)c;return 200;}
int esp_http_client_cleanup(void *c){(void)c;return 0;}
static void run(void){if(!setjmp(finished))task(task_context);}
int main(void)
{
    app_connectivity_t *s=calloc(1,sizeof(*s));assert(s);uint32_t token=0;
    assert(connection_http_start(s,"https://example.com",0,NULL,NULL,0,&token)==MOSAICO_BUSY);
    s->snapshot.wifi.state=MOSAICO_WIFI_IP_READY;
    uint8_t payload[128];memset(payload,'A',sizeof(payload));
    assert(connection_http_start(s,"https://example.com",1,NULL,payload,sizeof(payload),&token)==MOSAICO_OK);
    memset(payload,'B',sizeof(payload));
    assert(connection_http_start(s,"https://example.com",0,NULL,NULL,0,&token)==MOSAICO_BUSY);
    mosaico_http_result_t result;size_t copied=99;uint8_t output[512];
    assert(connection_http_read(s,token,0,output,sizeof(output),&copied,&result)==MOSAICO_BUSY && copied==0);
    assert(connection_http_finish(s,token)==MOSAICO_BUSY);
    response_size=16384;run();
    assert(request_bytes==128 && request[0]=='A' && request[127]=='A');
    assert(connection_http_read(s,token,16300,output,sizeof(output),&copied,&result)==MOSAICO_OK);
    assert(result.done && !result.transport_error && result.total==16384 && copied==84 && output[0]=='X');
    assert(connection_http_read(s,token+1,0,output,1,&copied,&result)==MOSAICO_ERROR);
    assert(connection_http_finish(s,token)==MOSAICO_OK);
    assert(connection_http_read(s,token,0,output,1,&copied,&result)==MOSAICO_ERROR);
    assert(connection_http_start(s,"http://example.com",0,NULL,NULL,0,&token)==MOSAICO_OK);
    response_size=16385;run();
    assert(connection_http_read(s,token,0,output,1,&copied,&result)==MOSAICO_OK && result.transport_error==ESP_ERR_INVALID_SIZE);
    assert(app_connectivity_client_close(s)==MOSAICO_OK);
    assert(connection_http_start(s,"http://example.com",0,NULL,NULL,0,&token)==MOSAICO_OK);
    assert(app_connectivity_client_close(s)==MOSAICO_BUSY);response_size=20;run();
    assert(connection_http_read(s,token,0,output,1,&copied,&result)==MOSAICO_OK && result.transport_error==ESP_ERR_INVALID_STATE);
    assert(app_connectivity_client_close(s)==MOSAICO_OK);
    assert(connection_http_start(s,"http://example.com",0,NULL,NULL,0,&token)==MOSAICO_OK);
    complete=false;response_size=20;run();
    assert(connection_http_read(s,token,0,output,1,&copied,&result)==MOSAICO_OK && result.transport_error==ESP_FAIL);
    assert(app_connectivity_client_close(s)==MOSAICO_OK);
    assert(s->snapshot.wifi.state==MOSAICO_WIFI_IP_READY);
    puts("System HTTP: copied body, bounded complete/oversize/truncated response, token rejection and cancellation drain passed");
    return 0; /* Production context/worker are deliberately resident. */
}
