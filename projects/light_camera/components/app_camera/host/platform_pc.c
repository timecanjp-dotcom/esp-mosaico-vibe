#include "app_camera.h"
#include "app_shell.h"
#include "photo_share.h"
#include "gsp_sim_bridge.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
int camera_native_jpeg(const uint16_t *,uint8_t **,size_t *);
static struct {
    esp_gsp_handle_t engine;
    app_shell_handle_t shell;
    app_shell_snapshot_t snapshot;
    app_camera_t camera;
    mosaico_media_v1 media;
    mosaico_camera_view last_view;
    bool sharing,share_painted;
    mosaico_photo_share_view share_view;
    uint16_t *pixels,*display[2];
    bool borrowed[2],leased,running,stopping,canvas_started,view_valid;
    uint8_t *jpeg;size_t jpeg_size;
    uint32_t actions,sequence;
    void *timer;FILE *file;
    char directory[512],temporary[560],published[560];
} sim;
static uint64_t now(void *p) { (void)p;return gsp_sim_bridge_time_ms(); }
static bool read_snapshot(void *p,app_shell_snapshot_t *s) { (void)p;*s=sim.snapshot;return true; }
static bool open_app(void *p)
{
    (void)p;if(sim.running)return false;sim.running=true;
    sim.snapshot.page=SHELL_WAITING;++sim.snapshot.revision;
    return app_camera_start(&sim.camera,&sim.media)==MOSAICO_OK;
}
static bool home(void *p)
{
    (void)p;
    if(sim.running) { sim.stopping=true;sim.snapshot.page=SHELL_STOPPING; }
    else sim.snapshot.page=SHELL_HOME;
    ++sim.snapshot.revision;return true;
}
static void action(void *p,uint32_t value) { (void)p;sim.actions|=value; }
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
    uint16_t canvas,visible;app_shell_video_bindings(&canvas,&visible);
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
    snprintf(sim.temporary,sizeof(sim.temporary),"%s/IMG_%08u.jpg.part",sim.directory,++sim.sequence);
    snprintf(sim.published,sizeof(sim.published),"%s/IMG_%08u.jpg",sim.directory,sim.sequence);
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
static int show(void *p,const mosaico_camera_view *v)
{
    (void)p;if(sim.view_valid && !memcmp(&sim.last_view,v,sizeof(*v)))return MOSAICO_OK;
    if(app_shell_camera_view(sim.engine,v)!=ESP_GSP_OK)return MOSAICO_ERROR;
    sim.last_view=*v;sim.view_valid=true;
    fprintf(stderr,"camera_sim: filter=%u saved=%u message=%u (synthetic camera)\n",v->filter,v->saved_count,v->message);
    const char *path=getenv("CAMERA_SIM_STATE");
    if(path) { FILE *f=fopen(path,"w");if(f) { fprintf(f,"{\"filter\":%u,\"saved\":%u,\"message\":%u}\n",v->filter,v->saved_count,v->message);fclose(f); } }
    return MOSAICO_OK;
}
static int open_share(void *p)
{
    (void)p;sim.sharing=true;sim.share_painted=false;
    sim.share_view=(mosaico_photo_share_view){.state=MOSAICO_SHARE_HOTSPOT};
    strcpy(sim.share_view.url,"http://192.168.4.1:8080/s/demo-passwordcdefdemo-passwordcdef/");
    strcpy(sim.share_view.ssid,"Mosaico-Photo-demo");strcpy(sim.share_view.password,"demo-password");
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
    return app_shell_photo_share_view(sim.engine,&sim.share_view)==ESP_GSP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}
static int close_share(void *p)
{
    (void)p;sim.sharing=false;sim.share_painted=false;sim.view_valid=false;
    return app_shell_photo_share_hide(sim.engine)==ESP_GSP_OK ? MOSAICO_OK : MOSAICO_BUSY;
}
static int close_camera(void *p)
{
    (void)p;if(sim.leased)return MOSAICO_BUSY;
    if(finish(NULL,0)!=MOSAICO_OK)return MOSAICO_BUSY;
    uint16_t canvas,visible;app_shell_video_bindings(&canvas,&visible);
    if(esp_gsp_set_visible(sim.engine,visible,false)!=ESP_GSP_OK)return MOSAICO_BUSY;
    if(sim.canvas_started) {
        if(esp_gsp_canvas_stop(sim.engine,canvas)!=ESP_GSP_OK)return MOSAICO_BUSY;
        sim.canvas_started=false;
    }
    if(sim.borrowed[0] || sim.borrowed[1])return MOSAICO_BUSY;
    sim.view_valid=false;app_shell_camera_hide(sim.engine);return MOSAICO_OK;
}
static void tick(esp_gsp_handle_t ui,void *p)
{
    (void)ui;(void)p;
    if(sim.stopping) {
        if(app_camera_stop(&sim.camera)==MOSAICO_OK) {
            sim.stopping=false;sim.running=false;sim.snapshot.page=SHELL_HOME;++sim.snapshot.revision;
        }
    } else if(sim.running && app_camera_poll(&sim.camera,0,now(NULL)*1000)!=MOSAICO_OK)
        fprintf(stderr,"camera_sim: poll failed\n");
}
esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    sim.engine=ui;sim.snapshot=(app_shell_snapshot_t){.revision=1,.page=SHELL_HOME,.app_count=1,.mirror_installed=true};
    strcpy(sim.snapshot.app_name,"light_camera");
    sim.pixels=malloc(480*480*2);sim.display[0]=malloc(480*480*2);sim.display[1]=malloc(480*480*2);
    if(!sim.pixels || !sim.display[0] || !sim.display[1])return ESP_GSP_ERR_NO_MEM;
    const char *directory=getenv("CAMERA_SIM_OUTPUT");
    if(!directory || strlen(directory)>=sizeof(sim.directory))return ESP_GSP_ERR_INVALID_ARG;
    strcpy(sim.directory,directory);if(mkdir(directory,0700)!=0 && access(directory,W_OK)!=0)return ESP_GSP_FAIL;
    sim.media=(mosaico_media_v1){.abi=1,.size=sizeof(sim.media),.open_camera=open_camera,
        .take_frame=take,.return_frame=returned,.present_frame=present,.encode_frame=encode,
        .begin_file=begin,.write_file=write_file,.finish_file=finish,.free_bytes=space,.actions=actions,.show_camera=show,.close=close_camera,
        .open_share=open_share,.poll_share=poll_share,.close_share=close_share};
    app_shell_platform_t platform={.open_mirror=open_app,.return_home=home,.read=read_snapshot,.time_ms=now,.app_action=action};
    int result=app_shell_create(ui,&platform,&sim.shell);if(result!=ESP_GSP_OK)return result;
    sim.timer=esp_gsp_timer_create(ui,50,tick,NULL);return sim.timer ? ESP_GSP_OK : ESP_GSP_ERR_NO_MEM;
}
void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    if(sim.timer)esp_gsp_timer_delete(ui,sim.timer);
    if(sim.running)(void)app_camera_stop(&sim.camera);
    app_shell_destroy(&sim.shell);free(sim.jpeg);
    /* Display allocations intentionally live until the backend exits because
     * the bridge may still retire its final render lease after deinit. */
}
