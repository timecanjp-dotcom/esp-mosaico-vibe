#include "mosaico_app_v2.h"
#include "mosaico_platform_v1.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
int mirror_entry(int,char **);
static const mosaico_app_v2 *app;
static unsigned publications,presents,releases,keys,events;
static int present_result,close_busy,fail_http,take_result=MOSAICO_BUSY;
static uint64_t now;
static char info[512],scale[8];
static const uint8_t valid[]={0xff,0xd8,0xff,0xd9},invalid[]={1,2,3,4};
static const uint8_t *pending;
static bool ap_open,http_open;
static int publish(void *ctx,const mosaico_app_v2 *value)
{ (void)ctx;++publications;app=value;return 0; }
static int ap(void *ctx,const char *ssid,const char *password,unsigned channel)
{
    (void)ctx;assert(!ap_open);assert(!strcmp(ssid,"Mosaico-Screen"));
    assert(!strcmp(password,"88888888") && channel==6);ap_open=true;return 0;
}
static int http(void *ctx,unsigned port,const char *post,const char *mime,
                const char *get,const char *header,size_t max)
{
    (void)ctx;assert(ap_open && port==8080 && max==262144);
    assert(!strcmp(post,"/frame") && !strcmp(get,"/info") && !strcmp(mime,"image/jpeg"));
    assert(!strcmp(header,"X-Mosaico-Scale"));
    if (fail_http) return -1;
    http_open=true;return 0;
}
static int update(void *ctx,const char *json,const char *mode)
{
    (void)ctx;assert(strlen(json)<sizeof(info));assert(strlen(mode)<sizeof(scale));
    strcpy(info,json);strcpy(scale,mode);return 0;
}
static int take(void *ctx,const uint8_t **bytes,size_t *size)
{
    (void)ctx;
    if (take_result!=MOSAICO_OK) return take_result;
    *bytes=pending;*size=4;take_result=MOSAICO_BUSY;return 0;
}
static int release(void *ctx,const uint8_t *bytes)
{ (void)ctx;assert(bytes==pending);++releases;return 0; }
static int present(void *ctx,const uint8_t *bytes,size_t size,mosaico_image_timing *timing)
{ (void)ctx;assert(bytes==valid && size==4);++presents;timing->decode_us=10;return present_result; }
static uint32_t input(void *ctx) { (void)ctx;unsigned result=events;events=0;return result; }
static int key(void *ctx,uint16_t usage) { (void)ctx;assert(usage==0xe9);++keys;return 0; }
static uint64_t clock_us(void *ctx) { (void)ctx;return now; }
static int close_all(void *ctx)
{
    (void)ctx;if(close_busy){--close_busy;return MOSAICO_BUSY;}
    ap_open=false;http_open=false;return MOSAICO_OK;
}
int main(void)
{
    mosaico_platform_v1 platform={.abi=1,.size=sizeof(platform),.open_ap=ap,.open_http=http,
        .set_info=update,.take_upload=take,.release_upload=release,.present_jpeg=present,
        .input_events=input,.consumer_key=key,.time_us=clock_us,.close=close_all};
    mosaico_host_v2 host={.abi=2,.size=sizeof(host),.publish=publish,.platform=&platform};
    char *argv[]={(char *)&host};
    host.size=offsetof(mosaico_host_v2,platform);
    assert(mirror_entry(1,argv)==MOSAICO_ERROR && publications==0);
    host.size=sizeof(host);platform.size=0;
    assert(mirror_entry(1,argv)==MOSAICO_ERROR && publications==0);
    platform.size=sizeof(platform);
    assert(mirror_entry(1,argv)==0 && publications==1);
    assert(!strcmp(app->app_id,"mirror") && app->abi==2 && app->version==1);
    void *context=NULL;assert(app->start(&context)==0 && context && ap_open && http_open);
    assert(strstr(info,"\"stream_edge\":240") && strstr(info,"\"max_frame_bytes\":262144"));
    assert(!strcmp(scale,"fit"));
    events=MOSAICO_INPUT_CLICK|MOSAICO_INPUT_DOUBLE_CLICK;
    assert(app->poll(context)==0 && !strcmp(scale,"zoom") && keys==1);
    events=MOSAICO_INPUT_CLICK;assert(app->poll(context)==0 && !strcmp(scale,"fill"));
    events=MOSAICO_INPUT_CLICK;assert(app->poll(context)==0 && !strcmp(scale,"fit"));
    pending=invalid;take_result=0;
    assert(app->poll(context)==0 && releases==1 && presents==0);
    assert(strstr(info,"\"rejected\":1"));
    pending=valid;take_result=0;
    assert(app->poll(context)==0 && releases==2 && presents==1);
    assert(strstr(info,"\"submitted\":1") && !strstr(info,"\"displayed\""));
    present_result=MOSAICO_BUSY;take_result=0;
    assert(app->poll(context)==0 && releases==3 && strstr(info,"\"rejected\":1"));
    now=2000000;assert(app->poll(context)==0 && strstr(info,"\"submit_fps_x100\":50"));
    take_result=MOSAICO_ERROR;assert(app->poll(context)==MOSAICO_ERROR);
    close_busy=1;assert(app->stop(context)==MOSAICO_BUSY && ap_open);
    assert(app->stop(context)==0 && !ap_open && !http_open);
    assert(app->poll(context)==MOSAICO_ERROR);
    fail_http=1;assert(app->start(&context)==MOSAICO_ERROR && context && ap_open);
    assert(app->stop(context)==0 && !ap_open);
    fail_http=0;take_result=MOSAICO_BUSY;
    assert(app->start(&context)==0 && strstr(info,"\"submitted\":0"));
    assert(app->stop(context)==0);
    puts("Independent mirror: ABI admission, phone protocol, frame release, scaling, HID, failed start, deferred stop and reopen passed");
    return 0;
}
