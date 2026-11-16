#ifdef MOSAICO_CAMERA_HOST_TEST
#include "camera_host_test_types.h"
#else
#include "platform_internal.h"
#include "mosaico_app_v2.h"
#include "mosaico_module_camera.h"
#include "app_shell.h"
#include "driver/jpeg_encode.h"
#include "esp_heap_caps.h"
#include "esp_littlefs.h"
#include "app_storage.h"
#endif
#include "platform_camera_pixels.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { PHOTO_JPEG_MAX=262144, PHOTO_STORAGE_RESERVE=524288 };
struct platform_camera {
    mosaico_camera_handle_t sensor;
    jpeg_encoder_handle_t encoder;
    uint16_t *pixels;
    uint8_t *jpeg,*encoder_pixels;
    size_t pixel_capacity,jpeg_capacity,encoder_pixel_capacity;
    bool frame_leased,sensor_frame_leased,ready,pending,view_valid;
    mosaico_camera_frame_t sensor_frame;
    FILE *file;
    uint32_t sequence;
    char directory[112],temporary[160],published[160];
    mosaico_camera_view view;
};
static uint32_t free_bytes(void *context)
{
    (void)context;size_t total=0,used=0;
    if (esp_littlefs_info("app_store",&total,&used)!=ESP_OK || used>total) return 0;
    size_t available=total-used;
    return available>UINT32_MAX ? UINT32_MAX : (uint32_t)available;
}
static int finish_file(void *context,uint32_t publish)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    if (!c) return MOSAICO_OK;
    if (c->file) {
        int result=fflush(c->file);
        if (result==0) result=fsync(fileno(c->file));
        int closed=fclose(c->file);c->file=NULL;
        if (result!=0 || closed!=0) return platform_error(p,"photo sync",ESP_FAIL);
    }
    if (!c->pending) return MOSAICO_OK;
    if (publish) {
        struct stat st;
        if (stat(c->published,&st)==0 || errno!=ENOENT || rename(c->temporary,c->published)!=0)
            return platform_error(p,"photo publish",ESP_FAIL);
    }
    /* Aborted/incomplete .part bytes are retained, never silently deleted. */
    c->pending=false;
    return MOSAICO_OK;
}
static int begin_file(void *context)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    if (!c || !c->ready || c->file || c->pending || !p->foreground_id[0]) return MOSAICO_ERROR;
    if (free_bytes(p)<PHOTO_STORAGE_RESERVE+PHOTO_JPEG_MAX) return MOSAICO_ERROR;
    snprintf(c->directory,sizeof(c->directory),"%s/%s/data",APP_STORAGE_ROOT,p->foreground_id);
    if (mkdir(c->directory,0700)!=0 && errno!=EEXIST) return platform_error(p,"photo directory",ESP_FAIL);
    for (unsigned attempt=0;attempt<1024;++attempt) {
        if (++c->sequence==0) return MOSAICO_ERROR;
        snprintf(c->temporary,sizeof(c->temporary),"%s/IMG_%08lu.jpg.part",c->directory,(unsigned long)c->sequence);
        snprintf(c->published,sizeof(c->published),"%s/IMG_%08lu.jpg",c->directory,(unsigned long)c->sequence);
        struct stat st;
        if (stat(c->published,&st)==0) continue;
        if (errno!=ENOENT) return MOSAICO_ERROR;
        int fd=open(c->temporary,O_CREAT|O_EXCL|O_WRONLY,0600);
        if (fd<0) { if(errno==EEXIST)continue;return MOSAICO_ERROR; }
        c->pending=true;c->file=fdopen(fd,"wb");
        if (!c->file) { close(fd);c->pending=false;return MOSAICO_ERROR; }
        return MOSAICO_OK;
    }
    return MOSAICO_ERROR;
}
static int write_file(void *context,const void *bytes,size_t size)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    if (!c || !c->file || !bytes || size<4 || size>PHOTO_JPEG_MAX
        || free_bytes(p)<size+PHOTO_STORAGE_RESERVE) return MOSAICO_ERROR;
    return fwrite(bytes,1,size,c->file)==size ? MOSAICO_OK : MOSAICO_ERROR;
}
static void released(void *context)
{
    platform_rgb_t *rgb=context;atomic_store(&rgb->borrowed,false);
}
static int present_frame(void *context,const uint16_t *pixels)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    if (p->closing || !c || !c->frame_leased || pixels!=c->pixels) return MOSAICO_ERROR;
    platform_rgb_t *rgb=NULL;
    for (unsigned i=0;i<2;++i)
        if (!atomic_load(&p->rgb[i].borrowed)) { rgb=&p->rgb[i];break; }
    if (!rgb) return MOSAICO_BUSY;
    if (!rgb->bytes) {
        rgb->bytes=heap_caps_aligned_alloc(64,PHOTO_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if (!rgb->bytes) return MOSAICO_ERROR;
        rgb->capacity=PHOTO_BYTES;
    }
    memcpy(rgb->bytes,pixels,PHOTO_BYTES);
    atomic_store(&rgb->borrowed,true);
    esp_gsp_err_t error=esp_gsp_canvas_try_push(p->ui,p->canvas_bind,rgb->bytes,PHOTO_EDGE*2,released,rgb);
    if (error!=ESP_GSP_OK) {
        atomic_store(&rgb->borrowed,false);
        return error==ESP_GSP_ERR_TIMEOUT ? MOSAICO_BUSY : MOSAICO_ERROR;
    }
    p->canvas_active=true;p->canvas_visible=true;
    return MOSAICO_OK;
}
static int take_frame(void *context,uint16_t **pixels)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    if (!pixels || !c || !c->ready || c->frame_leased || p->closing) return MOSAICO_ERROR;
    *pixels=NULL;
    if (c->sensor_frame_leased) return MOSAICO_ERROR;
    esp_err_t error=mosaico_camera_get_frame(c->sensor,&c->sensor_frame);
    if (error==ESP_ERR_TIMEOUT) return MOSAICO_BUSY;
    if (error!=ESP_OK) return platform_error(p,"camera frame",error);
    c->sensor_frame_leased=true;
    const mosaico_camera_frame_t *frame=&c->sensor_frame;
    bool converted=frame->pixel_format==V4L2_PIX_FMT_UYVY && photo_convert_uyvy(
        frame->data,frame->size,frame->width,frame->height,frame->bytes_per_line,c->pixels);
    /* Conversion is synchronous; no GSP/JPEG user holds the sensor frame. */
    error=mosaico_camera_return_frame(c->sensor,frame);
    if (error!=ESP_OK) return platform_error(p,"camera return",error);
    c->sensor_frame_leased=false;
    if (!converted) return MOSAICO_ERROR;
    c->frame_leased=true;*pixels=c->pixels;
    return MOSAICO_OK;
}
static int return_frame(void *context,const uint16_t *pixels)
{
    platform_camera_t *c=((app_platform_t *)context)->camera;
    if (!c || !c->frame_leased || c->pixels!=pixels) return MOSAICO_ERROR;
    c->frame_leased=false;return MOSAICO_OK;
}
static int encode_frame(void *context,const uint16_t *pixels,const uint8_t **jpeg,size_t *size)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    if (!c || !c->frame_leased || pixels!=c->pixels || !jpeg || !size) return MOSAICO_ERROR;
    if (!c->encoder) {
        const jpeg_encode_engine_cfg_t config={.timeout_ms=1000};
        esp_err_t err=jpeg_new_encoder_engine(&config,&c->encoder);
        if (err!=ESP_OK) return platform_error(p,"photo encoder",err);
    }
    if (!c->jpeg) {
        const jpeg_encode_memory_alloc_cfg_t config={.buffer_direction=JPEG_ENC_ALLOC_OUTPUT_BUFFER};
        c->jpeg=jpeg_alloc_encoder_mem(PHOTO_JPEG_MAX,&config,&c->jpeg_capacity);
        if (!c->jpeg || c->jpeg_capacity<PHOTO_JPEG_MAX) return MOSAICO_ERROR;
    }
    if (!c->encoder_pixels) {
        const jpeg_encode_memory_alloc_cfg_t allocation={.buffer_direction=JPEG_ENC_ALLOC_INPUT_BUFFER};
        c->encoder_pixels=jpeg_alloc_encoder_mem(PHOTO_EDGE*PHOTO_EDGE*3,&allocation,&c->encoder_pixel_capacity);
        if (!c->encoder_pixels || c->encoder_pixel_capacity<PHOTO_EDGE*PHOTO_EDGE*3) return MOSAICO_ERROR;
    }
    /* JPEG RGB888 is explicitly FOURCC BGR24. Expand native RGB565 once per
     * shutter to avoid relying on hardware RGB565 byte-order conventions. */
    for (unsigned i=0;i<PHOTO_EDGE*PHOTO_EDGE;++i) {
        unsigned pixel=pixels[i];
        c->encoder_pixels[i*3]=(uint8_t)((pixel&31)*255/31);
        c->encoder_pixels[i*3+1]=(uint8_t)(((pixel>>5)&63)*255/63);
        c->encoder_pixels[i*3+2]=(uint8_t)((pixel>>11)*255/31);
    }
    const jpeg_encode_cfg_t config={.width=PHOTO_EDGE,.height=PHOTO_EDGE,
        .src_type=JPEG_ENCODE_IN_FORMAT_RGB888,.sub_sample=JPEG_DOWN_SAMPLING_YUV420,
        .image_quality=80,.pixel_reverse=false};
    uint32_t length=0;
    esp_err_t err=jpeg_encoder_process(c->encoder,&config,c->encoder_pixels,PHOTO_EDGE*PHOTO_EDGE*3,
        c->jpeg,(uint32_t)c->jpeg_capacity,&length);
    if (err!=ESP_OK) return platform_error(p,"photo encode",err);
    if (length<4 || length>PHOTO_JPEG_MAX || c->jpeg[0]!=0xff || c->jpeg[1]!=0xd8
        || c->jpeg[length-2]!=0xff || c->jpeg[length-1]!=0xd9) return MOSAICO_ERROR;
    *jpeg=c->jpeg;*size=length;return MOSAICO_OK;
}
static int open_camera(void *context)
{
    app_platform_t *p=context;
    if (p->closing || !p->foreground_id[0]) return MOSAICO_ERROR;
    if (p->camera && p->camera->ready) return MOSAICO_OK;
    if (p->camera && platform_camera_close(p)!=MOSAICO_OK) return MOSAICO_ERROR;
    platform_camera_t *c=calloc(1,sizeof(*c));
    if (!c) return MOSAICO_ERROR;
    p->camera=c;
    const jpeg_encode_memory_alloc_cfg_t allocation={.buffer_direction=JPEG_ENC_ALLOC_INPUT_BUFFER};
    c->pixels=jpeg_alloc_encoder_mem(PHOTO_BYTES,&allocation,&c->pixel_capacity);
    if (!c->pixels || c->pixel_capacity<PHOTO_BYTES) return MOSAICO_ERROR;
    mosaico_camera_config_t config=MOSAICO_CAMERA_DEFAULT_CONFIG();
    config.frame_timeout_ms=30; /* One bounded dequeue per poll; no ELF callbacks. */
    esp_err_t error=mosaico_camera_new(&config,&c->sensor);
    if (error==ESP_OK) error=mosaico_camera_open(c->sensor);
    if (error==ESP_OK) error=mosaico_camera_start_stream(c->sensor);
    if (error!=ESP_OK) return platform_error(p,"camera open",error);
    c->ready=true;return MOSAICO_OK;
}
static uint32_t actions(void *context)
{
    return atomic_exchange(&((app_platform_t *)context)->app_actions,0);
}
static int show_camera(void *context,const mosaico_camera_view *view)
{
    app_platform_t *p=context;
    if (!view || view->size<sizeof(*view)) return MOSAICO_ERROR;
    platform_camera_t *c=p->camera;
    if (p->canvas_visible && c && c->view_valid && memcmp(&c->view,view,sizeof(*view))==0) return MOSAICO_OK;
    if (app_shell_camera_view(p->ui,view)!=ESP_GSP_OK) return MOSAICO_ERROR;
    p->canvas_visible=true;
    if (c) { c->view=*view;c->view_valid=true; }
    return MOSAICO_OK;
}
int platform_camera_close(void *context)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    if (!c) return app_shell_camera_hide(p->ui)==ESP_GSP_OK ? MOSAICO_OK : MOSAICO_BUSY;
    if (c->sensor_frame_leased) {
        if (mosaico_camera_return_frame(c->sensor,&c->sensor_frame)!=ESP_OK) return MOSAICO_BUSY;
        c->sensor_frame_leased=false;
    }
    if (c->frame_leased) return MOSAICO_BUSY;
    if (finish_file(p,0)!=MOSAICO_OK) return MOSAICO_BUSY;
    if (platform_image_close(p)!=MOSAICO_OK) return MOSAICO_BUSY;
    if (app_shell_camera_hide(p->ui)!=ESP_GSP_OK) return MOSAICO_BUSY;
    if (c->encoder) {
        if (jpeg_del_encoder_engine(c->encoder)!=ESP_OK) return MOSAICO_BUSY;
        c->encoder=NULL;
    }
    if (c->sensor) {
        if (mosaico_camera_del(c->sensor)!=ESP_OK) return MOSAICO_BUSY;
        c->sensor=NULL;
    }
    free(c->pixels);free(c->jpeg);free(c->encoder_pixels);free(c);p->camera=NULL;
    atomic_store(&p->app_actions,0);
    return MOSAICO_OK;
}
void platform_camera_services(app_platform_t *p)
{
    p->media=(mosaico_media_v1){.abi=1,.size=sizeof(p->media),.context=p,
        .open_camera=open_camera,.take_frame=take_frame,.return_frame=return_frame,
        .present_frame=present_frame,.encode_frame=encode_frame,.begin_file=begin_file,
        .write_file=write_file,.finish_file=finish_file,.free_bytes=free_bytes,
        .actions=actions,.show_camera=show_camera,.close=platform_camera_close
#ifndef MOSAICO_CAMERA_HOST_TEST
        ,.open_share=platform_photo_share_open,.poll_share=platform_photo_share_poll,
        .close_share=platform_photo_share_close
#endif
    };
}
