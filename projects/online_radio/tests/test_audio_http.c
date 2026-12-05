#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/time.h>
typedef void *esp_http_client_handle_t;
enum { ESP_OK=0,ESP_FAIL=-1,ESP_ERR_HTTP_EAGAIN=0x7007 };
static int64_t clock_us;
static unsigned calls,waits,limit;
static atomic_bool cancel;
static int set_result,read_result,socket_result;
static bool cancel_in_read;
static int esp_http_client_set_timeout_ms(void *client,int ms)
{(void)client;assert(ms==1000);return set_result;}
static int64_t esp_timer_get_time(void){return clock_us;}
static int esp_http_client_get_socket(void *client){(void)client;return 42;}
static int test_setsockopt(int socket,int level,int option,const void *value,socklen_t size)
{assert(socket==42 && level==SOL_SOCKET && option==SO_RCVTIMEO && size==sizeof(struct timeval));
 const struct timeval *t=value;assert(t->tv_sec==1 && !t->tv_usec);return socket_result;}
#define setsockopt test_setsockopt
static int esp_http_client_read(void *client,char *buffer,int bytes)
{
    (void)client;(void)buffer;assert(bytes==3072);++calls;clock_us+=1000000;
    if(cancel_in_read)atomic_store(&cancel,true);
    return waits++<limit ? -ESP_ERR_HTTP_EAGAIN : read_result;
}
#include "platform_audio_http.h"
static void reset(void)
{clock_us=0;calls=waits=limit=0;set_result=socket_result=0;read_result=192;cancel_in_read=false;atomic_store(&cancel,false);}
int main(void)
{
    char buffer[1];reset();limit=3;
    assert(platform_audio_http_read(NULL,buffer,3072,&cancel)==192 && calls==4);
    reset();limit=100;assert(platform_audio_http_read(NULL,buffer,3072,&cancel)==-ESP_ERR_HTTP_EAGAIN && calls==20);
    reset();atomic_store(&cancel,true);assert(platform_audio_http_read(NULL,buffer,3072,&cancel)==-1 && !calls);
    reset();limit=100;cancel_in_read=true;assert(platform_audio_http_read(NULL,buffer,3072,&cancel)==-1 && calls==1);
    reset();read_result=-1;assert(platform_audio_http_read(NULL,buffer,3072,&cancel)==-1 && calls==1);
    reset();read_result=0;assert(platform_audio_http_read(NULL,buffer,3072,&cancel)==0 && calls==1);
    reset();set_result=-1;assert(platform_audio_http_read(NULL,buffer,3072,&cancel)==-1 && !calls);
    reset();socket_result=-1;assert(platform_audio_http_read(NULL,buffer,3072,&cancel)==-1 && !calls);
    reset();limit=100;assert(platform_audio_http_read_bounded(NULL,buffer,3072,&cancel,5000000)==-ESP_ERR_HTTP_EAGAIN && calls==5);
    return 0;
}
