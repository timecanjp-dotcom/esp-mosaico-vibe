#include "app_camera.h"
#include "mosaico_platform_v1.h"
#include "platform_camera_pixels.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int app_main(int,char **);
typedef struct {
    mosaico_media_v1 media;
    mosaico_platform_v1 platform;
    mosaico_host_v2 host;
    const mosaico_app_v2 *descriptor;
    uint16_t *pixels,encoded,displayed;
    unsigned shots,writes,opens,returned,closes;
    uint32_t actions,space;
    int open_result,take_result,present_result,write_result,finish_result,close_result;
    bool leased;
    unsigned share_opens,share_polls,share_closes;
    int share_open_result,share_close_result;
    mosaico_camera_view view;
} fixture_t;
static fixture_t *f;
static const uint8_t jpg[]={0xff,0xd8,0xff,0xd9};
static int opened(void *p) { (void)p;++f->opens;return f->open_result; }
static int take(void *p,uint16_t **pixels)
{
    (void)p;if(f->take_result)return f->take_result;
    assert(!f->leased);f->leased=true;
    for(unsigned i=0;i<CAMERA_PIXELS;++i) f->pixels[i]=0xf800;
    *pixels=f->pixels;return MOSAICO_OK;
}
static int returned(void *p,const uint16_t *pixels)
{
    (void)p;assert(f->leased && pixels==f->pixels);f->leased=false;++f->returned;return MOSAICO_OK;
}
static int present(void *p,const uint16_t *pixels) { (void)p;f->displayed=pixels[0];return f->present_result; }
static int encode(void *p,const uint16_t *pixels,const uint8_t **bytes,size_t *size)
{
    (void)p;f->encoded=pixels[0];*bytes=jpg;*size=sizeof(jpg);return MOSAICO_OK;
}
static int begin(void *p) { (void)p;++f->shots;return MOSAICO_OK; }
static int write_file(void *p,const void *bytes,size_t size)
{
    (void)p;assert(bytes==jpg && size==sizeof(jpg));++f->writes;return f->write_result;
}
static int finish(void *p,uint32_t publish) { (void)p;(void)publish;return f->finish_result; }
static uint32_t space(void *p) { (void)p;return f->space; }
static uint32_t actions(void *p) { (void)p;uint32_t result=f->actions;f->actions=0;return result; }
static int show(void *p,const mosaico_camera_view *view) { (void)p;f->view=*view;return MOSAICO_OK; }
static int close_media(void *p) { (void)p;++f->closes;assert(!f->leased);return f->close_result; }
static int close_platform(void *p) { (void)p;return MOSAICO_OK; }
static uint32_t buttons(void *p) { (void)p;return 0; }
static uint64_t clock_us(void *p) { (void)p;return 0; }
static int publish(void *p,const mosaico_app_v2 *descriptor) { (void)p;f->descriptor=descriptor;return MOSAICO_OK; }
static int open_share(void *p) { (void)p;++f->share_opens;return f->share_open_result; }
static int poll_share(void *p) { (void)p;++f->share_polls;return MOSAICO_OK; }
static int close_share(void *p) { (void)p;++f->share_closes;return f->share_close_result; }
static void reset(void)
{
    uint16_t *pixels=f->pixels;memset(f,0,sizeof(*f));f->pixels=pixels;f->space=2000000;
    f->media=(mosaico_media_v1){.abi=1,.size=sizeof(f->media),.open_camera=opened,.take_frame=take,
        .return_frame=returned,.present_frame=present,.encode_frame=encode,.begin_file=begin,
        .write_file=write_file,.finish_file=finish,.free_bytes=space,.actions=actions,.show_camera=show,.close=close_media};
    f->platform=(mosaico_platform_v1){.abi=1,.size=sizeof(f->platform),.media=&f->media,
        .input_events=buttons,.time_us=clock_us,.close=close_platform};
    f->host=(mosaico_host_v2){.abi=2,.size=sizeof(f->host),.publish=publish,.platform=&f->platform};
}
static void controller_tests(void)
{
    app_camera_t app;
    reset();assert(app_camera_start(&app,&f->media)==MOSAICO_OK);
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK|MOSAICO_INPUT_DOUBLE_CLICK,0)==MOSAICO_OK);
    assert(f->view.filter==1 && f->shots==0);
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,100000)==MOSAICO_OK);
    assert(f->shots==1 && f->writes==1 && f->view.saved_count==1);
    assert(f->encoded==f->displayed && f->encoded!=0xf800 && f->view.message==MOSAICO_CAMERA_SAVED);
    f->actions=MOSAICO_ACTION_FILTER;
    assert(app_camera_poll(&app,0,200000)==MOSAICO_OK && f->view.filter==2);
    f->actions=MOSAICO_ACTION_PREVIOUS;
    assert(app_camera_poll(&app,0,300000)==MOSAICO_OK && f->view.filter==1);
    assert(app_camera_stop(&app)==MOSAICO_OK);
    reset();f->open_result=MOSAICO_ERROR;assert(app_camera_start(&app,&f->media)==0);
    assert(f->view.message==MOSAICO_CAMERA_UNAVAILABLE);
    f->open_result=0;assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,0)==0);
    assert(f->opens==2 && f->shots==1);assert(app_camera_stop(&app)==0);
    reset();assert(app_camera_start(&app,&f->media)==0);f->space=1;
    assert(app_camera_poll(&app,1,0)==0 && f->shots==0 && f->view.message==MOSAICO_CAMERA_NO_SPACE);
    assert(app_camera_stop(&app)==0);
    reset();assert(app_camera_start(&app,&f->media)==0);f->take_result=MOSAICO_BUSY;
    assert(app_camera_poll(&app,1,0)==0 && f->shots==0 && app.shutter_pending);
    f->take_result=0;f->present_result=MOSAICO_BUSY;
    assert(app_camera_poll(&app,0,100000)==0 && f->shots==1 && !app.shutter_pending);
    assert(app_camera_stop(&app)==0);
    reset();assert(app_camera_start(&app,&f->media)==0);f->write_result=MOSAICO_ERROR;
    assert(app_camera_poll(&app,1,0)==0 && f->view.saved_count==0 && f->view.message==MOSAICO_CAMERA_IO_ERROR);
    assert(!app.file_open && !f->leased);assert(app_camera_stop(&app)==0);
    reset();assert(app_camera_start(&app,&f->media)==0);f->finish_result=MOSAICO_ERROR;
    assert(app_camera_poll(&app,1,0)==0 && app.file_open && f->view.saved_count==0);
    assert(app_camera_stop(&app)==MOSAICO_BUSY);f->finish_result=0;f->close_result=MOSAICO_BUSY;
    assert(app_camera_stop(&app)==MOSAICO_BUSY);f->close_result=0;assert(app_camera_stop(&app)==0);
    for(unsigned i=0;i<100;++i) { assert(app_camera_start(&app,&f->media)==0);assert(app_camera_stop(&app)==0); }
}
static void transfer_tests(void)
{
    app_camera_t app;reset();
    assert(app_camera_start(&app,&f->media)==0);
    f->actions=MOSAICO_ACTION_SHARE;
    assert(app_camera_poll(&app,0,0)==0 && f->view.message==MOSAICO_CAMERA_SHARE_ERROR);
    f->media.open_share=open_share;f->media.poll_share=poll_share;f->media.close_share=close_share;
    f->actions=MOSAICO_ACTION_SHARE;
    assert(app_camera_poll(&app,0,100000)==0 && app.sharing && f->share_opens==1);
    unsigned shots=f->shots;
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,200000)==0 && f->shots==shots);
    f->share_close_result=MOSAICO_BUSY;f->actions=MOSAICO_ACTION_SHARE;
    assert(app_camera_poll(&app,0,300000)==0 && app.share_closing);
    assert(app_camera_stop(&app)==MOSAICO_BUSY && f->closes==1);
    f->share_close_result=0;
    assert(app_camera_poll(&app,0,400000)==0 && !app.sharing);
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,500000)==0 && f->shots==shots+1);
    f->share_open_result=MOSAICO_ERROR;f->share_close_result=MOSAICO_BUSY;f->actions=MOSAICO_ACTION_SHARE;
    assert(app_camera_poll(&app,0,600000)==0 && app.share_closing);
    f->share_close_result=0;assert(app_camera_stop(&app)==0);
    assert(!app.sharing && f->share_closes>=4);
}
static void abi_tests(void)
{
    reset();char *argv[]={(char *)&f->host};
    f->platform.size=offsetof(mosaico_platform_v1,media);assert(app_main(1,argv)==MOSAICO_ERROR);
    f->platform.size=sizeof(f->platform);f->media.size=offsetof(mosaico_media_v1,close);
    assert(app_main(1,argv)==MOSAICO_ERROR);f->media.size=sizeof(f->media);f->media.close=NULL;
    assert(app_main(1,argv)==MOSAICO_ERROR);f->media.close=close_media;
    assert(app_main(1,argv)==0 && f->descriptor && !strcmp(f->descriptor->app_id,"light_camera"));
    void *context=NULL;assert(f->descriptor->start(&context)==0);assert(f->descriptor->poll(context)==0);
    assert(f->descriptor->stop(context)==0);
}
static void conversion_tests(void)
{
    const uint8_t red[]={90,81,240,81,90,81,240,81};
    assert(photo_convert_uyvy(red,sizeof(red),2,2,4,f->pixels));
    assert((f->pixels[0]&0xf800)==0xf800 && (f->pixels[0]&31)<2);
    assert(f->pixels[CAMERA_PIXELS-1]==f->pixels[0]);
    assert(!photo_convert_uyvy(red,7,2,2,4,f->pixels));
    assert(!photo_convert_uyvy(red,8,3,2,4,f->pixels));
    assert(!photo_convert_uyvy(red,8,2,2,3,f->pixels));
    uint16_t sample=0x7bef;
    for(unsigned i=0;i<CAMERA_FILTERS;++i) { f->pixels[0]=sample;app_camera_filter(f->pixels,1,i);if(i==0)assert(f->pixels[0]==sample); }
}
int main(void)
{
    f=calloc(1,sizeof(*f));assert(f);f->pixels=malloc(CAMERA_PIXELS*sizeof(uint16_t));assert(f->pixels);
    controller_tests();transfer_tests();abi_tests();conversion_tests();free(f->pixels);free(f);
    puts("camera: ABI, filters, shutter gestures, capture/save, retry, storage-full and lifecycle checks passed");
}
