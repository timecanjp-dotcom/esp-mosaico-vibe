#include "app_camera_ui.h"
#include "mosaico_platform_v1.h"
#include "platform_camera_pixels.h"
#include "camera_ui_ids.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int app_main(int,char **);
typedef struct {
    mosaico_media_v1 media;
    app_camera_output_t output;
    mosaico_ui_v1 ui;
    uint32_t remaining;
    mosaico_platform_v1 platform;
    mosaico_host_v2 host;
    const mosaico_app_v2 *descriptor;
    uint16_t *pixels,encoded,displayed;
    unsigned shots,writes,opens,returned,closes,space_queries;
    uint32_t actions,space;
    int open_result,take_result,present_result,write_result,finish_result,close_result;
    bool leased;
    bool flash_lit;unsigned flash_ons,flash_offs;int flash_result;
    unsigned share_opens,share_polls,share_closes,review_opens,review_polls,review_closes;
    int review_open_result,review_close_result,review_direction,flip_result;unsigned flips;
    int share_open_result,share_close_result;
    mosaico_camera_view view;
    mosaico_photo_review_view review;
    uint32_t review_flags,deleted_id;
    unsigned deletes;
    int delete_result;
    uint16_t busy_bind;
    bool prompt_visible;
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
static uint32_t space(void *p) { (void)p;++f->space_queries;return f->space; }
static uint32_t actions(void *p) { (void)p;uint32_t result=f->actions;f->actions=0;return result; }
static int show(void *p,const mosaico_camera_view *view,uint32_t remaining) { (void)p;f->remaining=remaining;f->view=*view;return MOSAICO_OK; }
static int close_media(void *p) { (void)p;++f->closes;assert(!f->leased);return f->close_result; }
static int close_platform(void *p) { (void)p;return MOSAICO_OK; }
static uint32_t buttons(void *p) { (void)p;return 0; }
static uint64_t clock_us(void *p) { (void)p;return 0; }
static int publish(void *p,const mosaico_app_v2 *descriptor) { (void)p;f->descriptor=descriptor;return MOSAICO_OK; }
static int open_share(void *p) { (void)p;++f->share_opens;return f->share_open_result; }
static int poll_share(void *p) { (void)p;++f->share_polls;return MOSAICO_OK; }
static int close_share(void *p) { (void)p;++f->share_closes;return f->share_close_result; }
static int open_review(void *p) {(void)p;++f->review_opens;return f->review_open_result;}
static int poll_review(void *p,int32_t direction) {(void)p;++f->review_polls;f->review_direction=direction;return MOSAICO_OK;}
static int close_review(void *p) {(void)p;++f->review_closes;return f->review_close_result;}
static int flip_camera(void *p) {(void)p;++f->flips;return f->flip_result;}
static int set_flash(void *p,uint32_t enabled)
{(void)p;assert(enabled<=1);f->flash_lit=enabled;if(enabled)++f->flash_ons;else ++f->flash_offs;return enabled ? f->flash_result : MOSAICO_OK;}
static uint32_t no_actions(void *p){(void)p;return 0;}
static int review_view(void *p,mosaico_photo_review_view *v){(void)p;*v=f->review;return 0;}
static int delete_review(void *p,uint32_t id)
{(void)p;++f->deletes;f->deleted_id=id;if(!f->delete_result)f->review=(mosaico_photo_review_view){.state=MOSAICO_REVIEW_EMPTY};return f->delete_result;}
static int share_view(void *p,mosaico_photo_share_view *v){(void)p;*v=(mosaico_photo_share_view){0};return 0;}
static int output_review(void *p,const mosaico_photo_review_view *v,uint32_t flags){(void)p;(void)v;f->review_flags=flags;return 0;}
static int output_share(void *p,const mosaico_photo_share_view *v){(void)p;(void)v;return 0;}
static int ui_open(void *p,const mosaico_ui_config_v1 *c){(void)p;assert(c->bundle_size>64);return 0;}
static int ui_text(void *p,uint16_t b,const char *t){(void)p;(void)b;(void)t;return 0;}
static int ui_visible(void *p,uint16_t b,uint32_t v)
{(void)p;if(b==f->busy_bind)return MOSAICO_BUSY;if(b==UI_BIND_DELETE_PROMPT)f->prompt_visible=v!=0;return 0;}
static int ui_event(void *p,uint16_t *a){(void)p;(void)a;return MOSAICO_BUSY;}
const unsigned char camera_ui_bundle[64]={0};
const size_t camera_ui_bundle_size=sizeof(camera_ui_bundle)+1;
static void reset(void)
{
    uint16_t *pixels=f->pixels;memset(f,0,sizeof(*f));f->pixels=pixels;f->space=2000000;
    f->media=(mosaico_media_v1){.abi=1,.size=sizeof(f->media),.open_camera=opened,.take_frame=take,
        .return_frame=returned,.present_frame=present,.encode_frame=encode,.begin_file=begin,
        .write_file=write_file,.finish_file=finish,.free_bytes=space,.actions=actions,.close=close_media};
    f->output=(app_camera_output_t){.actions=no_actions,.camera=show,.review=output_review,.share=output_share};
    f->ui=(mosaico_ui_v1){.abi=1,.size=sizeof(f->ui),.open=ui_open,.text=ui_text,.visible=ui_visible,.next_event=ui_event,.close=close_platform};
    f->media.review_view=review_view;f->media.share_view=share_view;
    f->media.camera_filter_count=CAMERA_FILTERS;f->media.flip_camera=flip_camera;
    f->media.set_flash=set_flash;
    f->platform=(mosaico_platform_v1){.abi=1,.size=sizeof(f->platform),.media=&f->media,.ui=&f->ui,
        .input_events=buttons,.time_us=clock_us,.close=close_platform};
    f->host=(mosaico_host_v2){.abi=2,.size=sizeof(f->host),.publish=publish,.platform=&f->platform};
}
static void controller_tests(void)
{
    app_camera_t app;
    reset();assert(app_camera_start(&app,&f->media,&f->output)==MOSAICO_OK);
    assert(f->remaining==5);
    assert(app_camera_poll(&app,0,0)==0 && f->returned==1);
    assert(app_camera_poll(&app,0,16666)==0 && f->returned==1);
    assert(app_camera_poll(&app,0,33333)==0 && f->returned==2);
    assert(app_camera_stop(&app)==MOSAICO_OK);
    reset();assert(app_camera_start(&app,&f->media,&f->output)==MOSAICO_OK);
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK|MOSAICO_INPUT_DOUBLE_CLICK,0)==MOSAICO_OK);
    assert(f->view.filter==MOSAICO_FILTER_FUJI_CC && f->shots==0);
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,100000)==MOSAICO_OK);
    assert(f->shots==1 && f->writes==1 && f->view.saved_count==1 && f->remaining==296);
    assert(f->encoded==f->displayed && f->encoded!=0xf800 && f->view.message==MOSAICO_CAMERA_SAVED);
    f->actions=MOSAICO_ACTION_FILTER;
    assert(app_camera_poll(&app,0,200000)==MOSAICO_OK && f->view.filter==MOSAICO_FILTER_LEICA_MONO);
    f->actions=MOSAICO_ACTION_PREVIOUS;
    assert(app_camera_poll(&app,0,300000)==MOSAICO_OK && f->view.filter==MOSAICO_FILTER_FUJI_CC);
    const unsigned order[]={5,0,2,5,0,2,5,0};
    for(unsigned i=0;i<sizeof(order)/sizeof(order[0]);++i) {
        f->actions=MOSAICO_ACTION_FILTER;
        assert(app_camera_poll(&app,0,400000+i*100000)==0 && f->view.filter==order[i]);
    }
    f->actions=MOSAICO_ACTION_PREVIOUS;assert(app_camera_poll(&app,0,1200000)==0 && f->view.filter==5);
    f->actions=MOSAICO_ACTION_FACING;assert(app_camera_poll(&app,0,1300000)==0 && f->flips==1);
    unsigned shots=f->shots;f->flip_result=MOSAICO_ERROR;f->actions=MOSAICO_ACTION_FACING|MOSAICO_ACTION_SHUTTER;
    assert(app_camera_poll(&app,0,1400000)==0 && f->view.message==MOSAICO_CAMERA_IO_ERROR && f->shots==shots);
    assert(app_camera_stop(&app)==MOSAICO_OK);
    reset();assert(app_camera_start(&app,&f->media,&f->output)==0);
    for(unsigned i=0;i<300;++i)assert(app_camera_poll(&app,0,i*33333)==0);
    assert(f->space_queries==1);
    f->space=786431;assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,10000000)==0 && f->remaining==0 && !f->shots);
    f->space=786432;assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,10100000)==0 && f->remaining==1 && f->shots==1);
    assert(app_camera_stop(&app)==0);
    reset();f->open_result=MOSAICO_ERROR;assert(app_camera_start(&app,&f->media,&f->output)==0);
    assert(f->view.message==MOSAICO_CAMERA_UNAVAILABLE);
    f->open_result=0;assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,0)==0);
    assert(f->opens==2 && f->shots==1);assert(app_camera_stop(&app)==0);
    reset();assert(app_camera_start(&app,&f->media,&f->output)==0);f->space=1;
    assert(app_camera_poll(&app,1,0)==0 && f->shots==0 && f->view.message==MOSAICO_CAMERA_NO_SPACE);
    assert(app_camera_stop(&app)==0);
    reset();assert(app_camera_start(&app,&f->media,&f->output)==0);f->take_result=MOSAICO_BUSY;
    assert(app_camera_poll(&app,1,0)==0 && f->shots==0 && app.shutter_pending);
    f->take_result=0;f->present_result=MOSAICO_BUSY;
    assert(app_camera_poll(&app,0,100000)==0 && f->shots==1 && !app.shutter_pending);
    assert(app_camera_stop(&app)==0);
    reset();assert(app_camera_start(&app,&f->media,&f->output)==0);f->write_result=MOSAICO_ERROR;
    assert(app_camera_poll(&app,1,0)==0 && f->view.saved_count==0 && f->view.message==MOSAICO_CAMERA_IO_ERROR);
    assert(!app.file_open && !f->leased);assert(app_camera_stop(&app)==0);
    reset();assert(app_camera_start(&app,&f->media,&f->output)==0);f->finish_result=MOSAICO_ERROR;
    assert(app_camera_poll(&app,1,0)==0 && app.file_open && f->view.saved_count==0);
    assert(app_camera_stop(&app)==MOSAICO_BUSY);f->finish_result=0;f->close_result=MOSAICO_BUSY;
    assert(app_camera_stop(&app)==MOSAICO_BUSY);f->close_result=0;assert(app_camera_stop(&app)==0);
    for(unsigned i=0;i<100;++i) { assert(app_camera_start(&app,&f->media,&f->output)==0);assert(app_camera_stop(&app)==0); }
}
static void flash_tests(void)
{
    app_camera_t app;reset();assert(app_camera_start(&app,&f->media,&f->output)==0);
    assert(!f->view.flash_enabled && !f->flash_lit);
    f->actions=MOSAICO_ACTION_FLASH;assert(app_camera_poll(&app,0,0)==0);
    assert(f->view.flash_enabled && !f->flash_lit);
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,100000)==0);
    assert(f->flash_lit && !f->shots);
    assert(app_camera_poll(&app,0,200000)==0 && !f->shots);
    assert(app_camera_poll(&app,0,300000)==0 && f->shots==1 && !f->flash_lit);
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,400000)==0 && f->flash_lit);
    assert(app_camera_stop(&app)==0 && !f->flash_lit);
    reset();assert(app_camera_start(&app,&f->media,&f->output)==0);
    f->actions=MOSAICO_ACTION_FLASH;assert(app_camera_poll(&app,0,0)==0);
    f->take_result=MOSAICO_BUSY;
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,100000)==0 && f->flash_lit);
    assert(app_camera_poll(&app,0,1100000)==0 && !f->flash_lit && !f->shots && !app.shutter_pending);
    f->take_result=MOSAICO_ERROR;
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,1200000)==0 && !f->flash_lit);
    f->take_result=0;f->flash_result=MOSAICO_ERROR;
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,1300000)==0 && !f->flash_lit && !f->shots);
    f->flash_result=0;f->space=1;unsigned ons=f->flash_ons;
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,1400000)==0 && f->flash_ons==ons);
    f->space=2000000;
    assert(app_camera_poll(&app,MOSAICO_INPUT_CLICK,1500000)==0 && f->flash_lit);
    f->actions=MOSAICO_ACTION_SHARE;assert(app_camera_poll(&app,0,1600000)==0 && !f->flash_lit);
    assert(app_camera_stop(&app)==0);
    reset();f->media.size=offsetof(mosaico_media_v1,set_flash);
    assert(app_camera_start(&app,&f->media,&f->output)==0);
    f->actions=MOSAICO_ACTION_FLASH;assert(app_camera_poll(&app,0,0)==0 && !f->view.flash_enabled);
    assert(app_camera_stop(&app)==0);
}
static void transfer_tests(void)
{
    app_camera_t app;reset();
    assert(app_camera_start(&app,&f->media,&f->output)==0);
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
static void review_tests(void)
{
    app_camera_t app;reset();assert(app_camera_start(&app,&f->media,&f->output)==0);
    f->media.open_review=open_review;f->media.poll_review=poll_review;f->media.close_review=close_review;
    f->close_result=MOSAICO_BUSY;f->actions=MOSAICO_ACTION_REVIEW|MOSAICO_ACTION_SHUTTER;
    assert(app_camera_poll(&app,0,0)==0 && app.review_starting && !f->review_opens && !f->shots);
    f->close_result=0;assert(app_camera_poll(&app,0,100000)==0 && app.reviewing && f->review_opens==1);
    unsigned frames=f->returned;
    f->actions=MOSAICO_ACTION_SHUTTER;assert(app_camera_poll(&app,0,200000)==0 && f->review_direction==-1);
    f->actions=MOSAICO_ACTION_FILTER;assert(app_camera_poll(&app,0,300000)==0 && f->review_direction==1);
    f->actions=MOSAICO_ACTION_SHARE;assert(app_camera_poll(&app,1,400000)==0 && !f->shots && !f->share_opens && f->returned==frames);
    f->review_close_result=MOSAICO_BUSY;f->actions=MOSAICO_ACTION_REVIEW_BACK;
    assert(app_camera_poll(&app,0,500000)==0 && app.review_closing && f->opens==1);
    assert(app_camera_stop(&app)==MOSAICO_BUSY);
    f->review_close_result=0;assert(app_camera_poll(&app,0,600000)==0 && !app.reviewing && f->opens==2);
    assert(app_camera_poll(&app,1,700000)==0 && f->shots==1);
    f->review_open_result=MOSAICO_ERROR;f->actions=MOSAICO_ACTION_REVIEW;
    assert(app_camera_poll(&app,0,800000)==0 && app.review_closing);
    assert(app_camera_poll(&app,0,900000)==0 && !app.reviewing && f->opens==3);
    assert(app_camera_stop(&app)==0);
}
static void delete_tests(void)
{
    app_camera_t app;reset();
    f->media.open_review=open_review;f->media.poll_review=poll_review;f->media.close_review=close_review;
    f->media.delete_review=delete_review;
    f->review=(mosaico_photo_review_view){.state=MOSAICO_REVIEW_READY,.id=7,.index=1,.count=1};
    assert(app_camera_start(&app,&f->media,&f->output)==0);
    f->actions=MOSAICO_ACTION_REVIEW;assert(app_camera_poll(&app,0,0)==0);
    f->actions=MOSAICO_ACTION_DELETE_CONFIRM;assert(app_camera_poll(&app,0,1)==0 && !f->deletes);
    f->actions=MOSAICO_ACTION_REVIEW_DELETE|MOSAICO_ACTION_DELETE_CONFIRM;
    assert(app_camera_poll(&app,0,2)==0 && !f->deletes && (f->review_flags&CAMERA_REVIEW_CONFIRM_DELETE));
    f->actions=MOSAICO_ACTION_FILTER|MOSAICO_ACTION_SHARE;
    assert(app_camera_poll(&app,0,3)==0 && !f->review_direction && !f->deletes);
    f->actions=MOSAICO_ACTION_REVIEW_BACK;
    assert(app_camera_poll(&app,0,4)==0 && app.reviewing && !app.review_delete_id && !f->deletes);
    f->actions=MOSAICO_ACTION_REVIEW_DELETE;assert(app_camera_poll(&app,0,5)==0);
    f->delete_result=MOSAICO_ERROR;f->actions=MOSAICO_ACTION_DELETE_CONFIRM;
    assert(app_camera_poll(&app,0,6)==0 && f->deletes==1 && f->deleted_id==7 && app.review_delete_failed);
    f->actions=MOSAICO_ACTION_DELETE_CONFIRM;assert(app_camera_poll(&app,0,7)==0 && f->deletes==1);
    f->actions=MOSAICO_ACTION_REVIEW_DELETE;assert(app_camera_poll(&app,0,8)==0);
    f->delete_result=0;f->actions=MOSAICO_ACTION_DELETE_CONFIRM;
    assert(app_camera_poll(&app,0,9)==0 && f->deletes==2 && app.space_dirty && !app.review_delete_failed);
    f->actions=MOSAICO_ACTION_REVIEW_DELETE;assert(app_camera_poll(&app,0,10)==0 && !app.review_delete_id);
    f->actions=MOSAICO_ACTION_REVIEW_BACK;assert(app_camera_poll(&app,0,11)==0 && !app.reviewing && !app.space_dirty);
    assert(app_camera_stop(&app)==0);
}
static void review_render_retry_tests(void)
{
    reset();app_camera_ui_t ui;app_camera_ui_init(&ui,&f->ui,&f->media);
    mosaico_photo_review_view v={.state=MOSAICO_REVIEW_READY,.id=7,.index=1,.count=1};
    assert(ui.output.review(&ui,&v,CAMERA_REVIEW_CAN_DELETE)==0 && !f->prompt_visible);
    f->busy_bind=UI_BIND_REVIEW_BLANK;
    assert(ui.output.review(&ui,&v,CAMERA_REVIEW_CAN_DELETE|CAMERA_REVIEW_CONFIRM_DELETE)==0 && f->prompt_visible);
    f->busy_bind=0;
    assert(ui.output.review(&ui,&v,CAMERA_REVIEW_CAN_DELETE)==0 && !f->prompt_visible);
}
static void abi_tests(void)
{
    reset();char *argv[]={(char *)&f->host};
    f->platform.size=offsetof(mosaico_platform_v1,media);assert(app_main(1,argv)==MOSAICO_ERROR);
    f->platform.size=sizeof(f->platform);f->media.size=offsetof(mosaico_media_v1,close);
    assert(app_main(1,argv)==MOSAICO_ERROR);f->media.size=sizeof(f->media);f->media.close=NULL;
    assert(app_main(1,argv)==MOSAICO_ERROR);f->media.close=close_media;
    f->media.size=offsetof(mosaico_media_v1,camera_filter_count);
    assert(app_main(1,argv)==MOSAICO_ERROR);f->media.size=sizeof(f->media);
    f->media.camera_filter_count=5;assert(app_main(1,argv)==MOSAICO_ERROR);
    f->media.camera_filter_count=CAMERA_FILTERS;f->media.flip_camera=flip_camera;
    f->media.open_review=open_review;f->media.poll_review=poll_review;f->media.close_review=close_review;
    f->media.size=offsetof(mosaico_media_v1,close_review);assert(app_main(1,argv)==MOSAICO_ERROR);f->media.size=sizeof(f->media);
    f->media.size=offsetof(mosaico_media_v1,flip_camera);assert(app_main(1,argv)==MOSAICO_ERROR);f->media.size=sizeof(f->media);
    assert(app_main(1,argv)==0 && f->descriptor && !strcmp(f->descriptor->app_id,"light_camera"));
    void *context=NULL;assert(f->descriptor->start(&context)==0);assert(f->descriptor->poll(context)==0);
    assert(f->descriptor->stop(context)==0);
}
static void conversion_tests(void)
{
    const uint8_t red[]={90,81,240,81,90,81,240,81};
    assert(photo_convert_uyvy(red,sizeof(red),2,2,4,f->pixels));
    assert(photo_convert_uyvy(red,sizeof(red),2,2,0,f->pixels));
    assert(!photo_convert_uyvy(red,7,2,2,0,f->pixels));
    assert(!photo_convert_uyvy(red,8,UINT32_MAX,2,0,f->pixels));
    assert((f->pixels[0]&0xf800)==0xf800 && (f->pixels[0]&31)<2);
    assert(f->pixels[CAMERA_PIXELS-1]==f->pixels[0]);
    assert(!photo_convert_uyvy(red,7,2,2,4,f->pixels));
    assert(!photo_convert_uyvy(red,8,3,2,4,f->pixels));
    assert(!photo_convert_uyvy(red,8,2,2,3,f->pixels));
    uint16_t sample=0x7bef;
    for(unsigned i=0;i<CAMERA_FILTERS;++i) { f->pixels[0]=sample;app_camera_filter(f->pixels,1,i);if(i==0 || i==1 || i==3 || i==4)assert(f->pixels[0]==sample); }
    /* Fingerprints of the original per-pixel formulas over all RGB565 colors.
     * Switch between filters to exercise regeneration of the single table. */
    const unsigned filters[]={MOSAICO_FILTER_FUJI_CC,MOSAICO_FILTER_LEICA_MONO,MOSAICO_FILTER_FUJI_CC};
    const uint32_t expected[]={0xe492a9a6,0xea937f8e,0xe492a9a6};
    for(unsigned pass=0;pass<3;++pass) {
        for(unsigned color=0;color<=UINT16_MAX;++color) f->pixels[color]=(uint16_t)color;
        app_camera_filter(f->pixels,UINT16_MAX+1u,filters[pass]);
        uint32_t fingerprint=2166136261u;
        for(unsigned color=0;color<=UINT16_MAX;++color)
            fingerprint=(fingerprint^f->pixels[color])*16777619u;
        assert(fingerprint==expected[pass]);
    }
    uint16_t palette[]={0,0xffff,0xf800,0x07e0,0x001f,0x7bef};
    app_camera_filter(palette,6,MOSAICO_FILTER_LEICA_MONO);
    assert(palette[0]==0 && palette[1]==0xffff);
    for(unsigned i=0;i<6;++i) {
        unsigned r=palette[i]>>11,g=(palette[i]>>5)&63,b=palette[i]&31;
        assert(r==b && g/2==r);
    }
    uint16_t cc=0xf800;app_camera_filter(&cc,1,MOSAICO_FILTER_FUJI_CC);assert(cc!=0xf800);
}
int main(void)
{
    f=calloc(1,sizeof(*f));assert(f);f->pixels=malloc(CAMERA_PIXELS*sizeof(uint16_t));assert(f->pixels);
    controller_tests();flash_tests();transfer_tests();review_tests();delete_tests();review_render_retry_tests();abi_tests();conversion_tests();free(f->pixels);free(f);
    puts("camera: ABI, filters, shutter gestures, capture/save, retry, storage-full and lifecycle checks passed");
}
