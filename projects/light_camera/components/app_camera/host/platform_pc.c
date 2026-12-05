#include "app_camera_ui.h"
#include "camera_ui_ids.h"
#include "photo_share.h"
#include "gsp_sim_bridge.h"
#include "photo_review_native_types.h"
#include "platform_pixels.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
int camera_native_decode(const uint8_t *,size_t,uint16_t *);
static app_platform_t review;
int camera_native_jpeg(const uint16_t *,uint8_t **,size_t *);
static struct {
    esp_gsp_handle_t engine;
    app_camera_ui_t ui;
    mosaico_ui_v1 ui_service;
    unsigned page;
    uint16_t events[16];unsigned event_read,event_write;
    app_camera_t camera;
    mosaico_media_v1 media;
    mosaico_camera_view last_view;
    bool sharing,share_painted,state_valid,state_review,front,state_front,state_sharing;
    unsigned state_page,state_screen;mosaico_camera_view state_view;
    mosaico_photo_share_view share_view;
    uint16_t *pixels,*display[2];
    bool borrowed[2],leased,running,stopping,canvas_started,view_valid;
    uint8_t *jpeg;size_t jpeg_size;
    uint32_t actions,sequence;
    void *timer;FILE *file;
    char directory[512],temporary[576],published[568];
} sim;
static uint64_t now(void *p) { (void)p;return gsp_sim_bridge_time_ms(); }
static bool home(void *p)
{(void)p;sim.stopping=true;sim.page=3;return true;}
static void event(esp_gsp_handle_t ui,const esp_gsp_event_t *e,void *p)
{
    (void)ui;(void)p;if(e->type!=ESP_GSP_EVENT_CALL)return;
    if(e->action_id==UI_ACTION_RETURN_HOME){home(NULL);return;}
    if(sim.event_write-sim.event_read<16)sim.events[sim.event_write++%16]=e->action_id;
}
static int ui_text(void *p,uint16_t bind,const char *text)
{(void)p;return esp_gsp_set_text(sim.engine,bind,text)==ESP_GSP_OK ? MOSAICO_OK : MOSAICO_BUSY;}
static int ui_visible(void *p,uint16_t bind,uint32_t value)
{(void)p;return esp_gsp_set_visible(sim.engine,bind,value!=0)==ESP_GSP_OK ? MOSAICO_OK : MOSAICO_BUSY;}
static int ui_event(void *p,uint16_t *action)
{(void)p;if(sim.event_read==sim.event_write)return MOSAICO_BUSY;*action=sim.events[sim.event_read++%16];return MOSAICO_OK;}
static int open_camera(void *p) { (void)p;return getenv("CAMERA_SIM_NO_SENSOR") ? MOSAICO_ERROR : MOSAICO_OK; }
static int take(void *p,uint16_t **pixels)
{
    (void)p;if(sim.leased)return MOSAICO_ERROR;
    for(unsigned y=0;y<480;++y) for(unsigned x=0;x<480;++x) {
        unsigned red=x*31/479,green=y*63/479,blue=(x+y)*31/958;
        if(x>90 && x<390 && y>110 && y<330) { red=26;green=32;blue=7; }
        if(x>160 && x<320 && y>150 && y<290) { red=6;green=46;blue=27; }
        sim.pixels[y*480+x]=(uint16_t)((red<<11)|(green<<5)|blue);
    }
    sim.leased=true;*pixels=sim.pixels;return MOSAICO_OK;
}
static int returned(void *p,const uint16_t *pixels)
{
    (void)p;if(!sim.leased || pixels!=sim.pixels)return MOSAICO_ERROR;sim.leased=false;return MOSAICO_OK;
}
static void released(void *p) { *(bool *)p=false; }
static int present(void *p,const uint16_t *pixels)
{
    (void)p;unsigned index=0;while(index<2 && sim.borrowed[index])++index;
    if(index==2)return MOSAICO_BUSY;
    memcpy(sim.display[index],pixels,480*480*2);sim.borrowed[index]=true;
    uint16_t canvas=UI_BIND_VIDEO_CANVAS,visible=UI_BIND_VIDEO_VISIBLE;
    (void)visible;
    int result=esp_gsp_canvas_try_push(sim.engine,canvas,sim.display[index],960,released,&sim.borrowed[index]);
    if(result!=ESP_GSP_OK)sim.borrowed[index]=false;
    else sim.canvas_started=true;
    return result==ESP_GSP_OK ? MOSAICO_OK : MOSAICO_BUSY;
}
static int encode(void *p,const uint16_t *pixels,const uint8_t **jpeg,size_t *size)
{
    (void)p;free(sim.jpeg);sim.jpeg=NULL;
    if(camera_native_jpeg(pixels,&sim.jpeg,&sim.jpeg_size)!=0)return MOSAICO_ERROR;
    *jpeg=sim.jpeg;*size=sim.jpeg_size;return MOSAICO_OK;
}
static int begin(void *p)
{
    (void)p;if(sim.file)return MOSAICO_ERROR;
    char filename[PHOTO_SHARE_FILENAME_BYTES],folder[532];
    if (!photo_share_next(sim.directory,"2026-11-20-12-14-08",&sim.sequence,filename)) return MOSAICO_ERROR;
    snprintf(folder,sizeof(folder),"%s/IMG_%08u",sim.directory,sim.sequence);
    if (mkdir(folder,0700)!=0) return MOSAICO_ERROR;
    snprintf(sim.published,sizeof(sim.published),"%s/%s",folder,filename);
    snprintf(sim.temporary,sizeof(sim.temporary),"%s.part",sim.published);
    /* Test run directory is unique; simulator never opens a device or NAND. */
    sim.file=fopen(sim.temporary,"wb");return sim.file ? MOSAICO_OK : MOSAICO_ERROR;
}
static int write_file(void *p,const void *bytes,size_t size)
{
    (void)p;return sim.file && fwrite(bytes,1,size,sim.file)==size ? MOSAICO_OK : MOSAICO_ERROR;
}
static int finish(void *p,uint32_t publish)
{
    (void)p;if(!sim.file)return MOSAICO_OK;
    int result=fclose(sim.file);sim.file=NULL;
    if(!result && publish)result=rename(sim.temporary,sim.published);
    return result ? MOSAICO_ERROR : MOSAICO_OK;
}
static uint32_t space(void *p) { (void)p;return getenv("CAMERA_SIM_FULL") ? 0 : 4000000; }
static uint32_t actions(void *p) { (void)p;uint32_t value=sim.actions;sim.actions=0;return value; }
static int close_camera(void *);
static int open_share(void *p)
{
    (void)p;sim.sharing=true;sim.share_painted=false;
    sim.share_view=(mosaico_photo_share_view){.state=MOSAICO_SHARE_HOTSPOT};
    strcpy(sim.share_view.url,"http://192.168.4.1:8080/s/0123456789abcdef0123456789abcdef/");
    strcpy(sim.share_view.ssid,"Mosaico-Screen");strcpy(sim.share_view.password,"demo-password");
    strcpy(sim.share_view.address,"192.168.4.1:8080");
    fprintf(stderr,"camera_sim: synthetic share QR only, no real Wi-Fi/HTTP server\n");
    return MOSAICO_OK;
}
static int poll_share(void *p)
{
    (void)p;
    if (!sim.share_painted) {
        if (!photo_share_qr(sim.pixels,sim.share_view.url)) return MOSAICO_ERROR;
        int result=present(NULL,sim.pixels);if(result!=MOSAICO_OK)return result;
        sim.share_painted=true;
    }
    return MOSAICO_OK;
}
static int close_share(void *p)
{
    (void)p;sim.sharing=false;sim.share_painted=false;sim.view_valid=false;
    return close_camera(NULL);
}
static int close_camera(void *p)
{
    (void)p;if(sim.leased)return MOSAICO_BUSY;
    if(finish(NULL,0)!=MOSAICO_OK)return MOSAICO_BUSY;
    uint16_t canvas=UI_BIND_VIDEO_CANVAS,visible=UI_BIND_VIDEO_VISIBLE;
    (void)visible;
    if(esp_gsp_set_visible(sim.engine,visible,false)!=ESP_GSP_OK)return MOSAICO_BUSY;
    if(sim.canvas_started) {
        if(esp_gsp_canvas_stop(sim.engine,canvas)!=ESP_GSP_OK)return MOSAICO_BUSY;
        sim.canvas_started=false;
    }
    if(sim.borrowed[0] || sim.borrowed[1])return MOSAICO_BUSY;
    sim.view_valid=false;return MOSAICO_OK;
}
void mosaico_interact_keys_set_active(bool active) {(void)active;}
int platform_present_jpeg(void *context,const uint8_t *bytes,size_t size,mosaico_image_timing *timing)
{
    app_platform_t *p=context;(void)timing;
    if(camera_native_decode(bytes,size,p->pixels)!=0)return MOSAICO_ERROR;
    platform_review_pixels(p->pixels);return present(NULL,p->pixels);
}
int platform_image_close(app_platform_t *p)
{int result=close_camera(NULL);if(result==MOSAICO_OK)p->canvas_visible=false;return result;}
static int flip_camera(void *p) {(void)p;sim.front=!sim.front;sim.view_valid=false;return 0;}
static int set_flash(void *p,uint32_t enabled) {(void)p;return enabled<=1 ? MOSAICO_OK : MOSAICO_ERROR;}
static int review_open(void *p) {(void)p;return platform_photo_review_open(&review);}
static int review_poll(void *p,int32_t direction) {(void)p;return platform_photo_review_poll(&review,direction);}
static int review_close(void *p) {(void)p;return platform_photo_review_close(&review);}
static int review_delete(void *p,uint32_t id) {(void)p;return platform_photo_review_delete(&review,id);}
static int review_view(void *p,mosaico_photo_review_view *out)
{(void)p;return platform_photo_review_view(&review,out);}
static int review_filename(void *p,char *out,size_t capacity)
{(void)p;return platform_photo_review_filename(&review,out,capacity);}
static int share_view(void *p,mosaico_photo_share_view *out)
{(void)p;*out=sim.share_view;return MOSAICO_OK;}
static void publish_state(void)
{
    if(!sim.camera.reviewing && sim.state_valid && sim.state_sharing==sim.camera.sharing && sim.state_screen==sim.ui.screen && sim.state_page==sim.page && sim.state_review==sim.camera.reviewing && sim.state_front==sim.front
        && !memcmp(&sim.state_view,&sim.camera.view,sizeof(sim.state_view)))return;
    const char *path=getenv("CAMERA_SIM_STATE");if(!path)return;
    FILE *file=fopen(path,"w");if(!file)return;
    int result=fprintf(file,"{\"page\":%u,\"error\":%u,\"flash_enabled\":%u,\"camera_filter\":%u,\"saved_count\":%u,\"reviewing\":%s,\"front\":%s,\"review_index\":%u,\"photo_count\":%u,\"sharing\":%s,\"ui_screen\":%u,\"delete_pending\":%s,\"delete_failed\":%s}\n",
        (unsigned)sim.page,(unsigned)0,sim.camera.view.flash_enabled,sim.camera.view.filter,
        sim.camera.view.saved_count,sim.camera.reviewing ? "true" : "false",sim.front ? "true" : "false",sim.ui.review.index,sim.ui.review.count,sim.camera.sharing ? "true" : "false",sim.ui.screen,sim.camera.review_delete_id ? "true" : "false",sim.camera.review_delete_failed ? "true" : "false");
    if(fclose(file)!=0 || result<0)return;
    sim.state_valid=true;sim.state_page=sim.page;sim.state_review=sim.camera.reviewing;sim.state_front=sim.front;sim.state_view=sim.camera.view;sim.state_sharing=sim.camera.sharing;sim.state_screen=sim.ui.screen;
}
static void tick(esp_gsp_handle_t ui,void *p)
{
    (void)ui;(void)p;
    if(sim.stopping) {
        if(app_camera_stop(&sim.camera)==MOSAICO_OK) {
            sim.stopping=false;sim.running=false;sim.page=0;
        }
    } else if(sim.running && app_camera_poll(&sim.camera,0,now(NULL)*1000)!=MOSAICO_OK)
        fprintf(stderr,"camera_sim: poll failed\n");
    publish_state();
}
esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    sim.engine=ui;sim.page=2;
    sim.pixels=malloc(480*480*2);sim.display[0]=malloc(480*480*2);sim.display[1]=malloc(480*480*2);
    if(!sim.pixels || !sim.display[0] || !sim.display[1])return ESP_GSP_ERR_NO_MEM;
    const char *directory=getenv("CAMERA_SIM_OUTPUT");
    if(!directory || strlen(directory)>=sizeof(sim.directory))return ESP_GSP_ERR_INVALID_ARG;
    if(mkdir(directory,0700)!=0 && errno!=EEXIST)return ESP_GSP_FAIL;
    int length=snprintf(sim.directory,sizeof(sim.directory),"%s/light_camera",directory);
    if(length<0 || (size_t)length>=sizeof(sim.directory))return ESP_GSP_ERR_INVALID_ARG;
    if(mkdir(sim.directory,0700)!=0 && errno!=EEXIST)return ESP_GSP_FAIL;
    length=snprintf(sim.directory,sizeof(sim.directory),"%s/light_camera/data",directory);
    if(length<0 || (size_t)length>=sizeof(sim.directory))return ESP_GSP_ERR_INVALID_ARG;
    if(mkdir(sim.directory,0700)!=0 && errno!=EEXIST)return ESP_GSP_FAIL;
    review.ui=ui;review.root=directory;review.pixels=sim.pixels;strcpy(review.foreground_id,"light_camera");
    sim.media=(mosaico_media_v1){.abi=1,.size=sizeof(sim.media),.open_camera=open_camera,
        .take_frame=take,.return_frame=returned,.present_frame=present,.encode_frame=encode,
        .begin_file=begin,.write_file=write_file,.finish_file=finish,.free_bytes=space,.actions=actions,.close=close_camera,
        .open_share=open_share,.poll_share=poll_share,.close_share=close_share,
        .open_review=review_open,.poll_review=review_poll,.close_review=review_close,.flip_camera=flip_camera,
        .review_view=review_view,.share_view=share_view,.set_flash=set_flash,.delete_review=review_delete,
        .review_filename=review_filename};
    sim.ui_service=(mosaico_ui_v1){.abi=1,.size=sizeof(sim.ui_service),.text=ui_text,.visible=ui_visible,.next_event=ui_event};
    app_camera_ui_init(&sim.ui,&sim.ui_service,&sim.media);
    if(esp_gsp_on_event(ui,event,NULL)!=ESP_GSP_OK)return ESP_GSP_FAIL;
    if(app_camera_start(&sim.camera,&sim.media,&sim.ui.output)!=MOSAICO_OK)return ESP_GSP_FAIL;
    sim.running=true;
    sim.timer=esp_gsp_timer_create(ui,50,tick,NULL);return sim.timer ? ESP_GSP_OK : ESP_GSP_ERR_NO_MEM;
}
void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    if(sim.timer)esp_gsp_timer_delete(ui,sim.timer);
    if(sim.running)(void)app_camera_stop(&sim.camera);
    free(sim.jpeg);
    /* Display allocations intentionally live until the backend exits because
     * the bridge may still retire its final render lease after deinit. */
}
