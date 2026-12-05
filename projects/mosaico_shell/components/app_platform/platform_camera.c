#ifdef MOSAICO_CAMERA_HOST_TEST
#include "camera_host_test_types.h"
#else
#include "platform_internal.h"
#include "mosaico_app_v2.h"
#include "mosaico_module_camera.h"
#include "driver/jpeg_encode.h"
#include "esp_heap_caps.h"
#include "esp_cache.h"
#include "driver/ppa.h"
#include "bsp/esp_mosaico.h"
#include "mosaico_interact_keys.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_littlefs.h"
#include "nvs.h"
#include "app_storage.h"
#endif
#include "platform_camera_pixels.h"
#include "camera_sound.h"
#include "photo_share.h"
#include "recorder_filename.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { PHOTO_JPEG_MAX=MOSAICO_PHOTO_JPEG_MAX, PHOTO_STORAGE_RESERVE=MOSAICO_PHOTO_STORAGE_RESERVE, PHOTO_CROP_EDGE=480,
       PHOTO_DMA_ALIGNMENT=128, PHOTO_FILE_OVERHEAD=4096, KEY_RETRY_INTERVAL_US=1000000 };
struct platform_camera {
    mosaico_camera_handle_t sensor;
    jpeg_encoder_handle_t encoder;
    ppa_client_handle_t ppa;
    ppa_srm_oper_config_t transform;
    camera_sound_t sound;
    uint16_t *pixels;
    uint8_t *jpeg,*encoder_pixels;
    size_t pixel_capacity,jpeg_capacity,encoder_pixel_capacity;
    bool frame_leased,sensor_frame_leased,ready,pending;
    bool sound_ready,front;
    mosaico_camera_frame_t sensor_frame;
    FILE *file;
    uint32_t sequence,file_bytes,processed,submitted;
    uint8_t stream_buffers, motion_frames_discarded;
    int64_t stats_start_us;
    char directory[112],temporary[200],published[192];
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
        ++p->photo_saved;
        ESP_LOGI("camera_keys","Photo published: %s",c->published);
        if (c->sound_ready && camera_sound_play(&c->sound)!=ESP_OK)
            platform_error(p,"shutter sound",ESP_FAIL);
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
    const char *album=p->foreground_id;
    if (platform_motion_camera_selected(p)) album="light_camera";
    snprintf(c->directory,sizeof(c->directory),"%s/%s/data",APP_STORAGE_ROOT,album);
    if (mkdir(c->directory,0700)!=0 && errno!=EEXIST) return platform_error(p,"photo directory",ESP_FAIL);
    char timestamp[RECORDER_TIMESTAMP_BYTES],filename[PHOTO_SHARE_FILENAME_BYTES];
    bool dated=recorder_start_timestamp(time(NULL),timestamp);
    if (!photo_share_next(c->directory,dated ? timestamp : NULL,&c->sequence,filename))
        return platform_error(p,"photo filename",ESP_FAIL);
    if (dated) {
        char directory[144];
        snprintf(directory,sizeof(directory),"%s/IMG_%08lu",c->directory,(unsigned long)c->sequence);
        if (mkdir(directory,0700)!=0) return platform_error(p,"dated photo directory",ESP_FAIL);
        snprintf(c->published,sizeof(c->published),"%s/%s",directory,filename);
    }
    for (unsigned attempt=0;attempt<1024;++attempt) {
        if (!dated)
            snprintf(c->published,sizeof(c->published),"%s/IMG_%08lu.jpg",c->directory,(unsigned long)c->sequence);
        int length=snprintf(c->temporary,sizeof(c->temporary),"%s.part",c->published);
        if (length<0 || (size_t)length>=sizeof(c->temporary)) return MOSAICO_ERROR;
        struct stat st;
        if (stat(c->published,&st)==0) return MOSAICO_ERROR;
        if (errno!=ENOENT) return MOSAICO_ERROR;
        int fd=open(c->temporary,O_CREAT|O_EXCL|O_WRONLY,0600);
        if (fd<0) {
            if (!dated && errno==EEXIST && c->sequence<UINT32_MAX) {++c->sequence;continue;}
            return MOSAICO_ERROR;
        }
        c->file_bytes=0;c->pending=true;c->file=fdopen(fd,"wb");
        if (!c->file) { close(fd);c->pending=false;return MOSAICO_ERROR; }
        return MOSAICO_OK;
    }
    return MOSAICO_ERROR;
}
static int write_file(void *context,const void *bytes,size_t size)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    if (!c || !c->file || !bytes || size<4 || size>PHOTO_JPEG_MAX-c->file_bytes
        || free_bytes(p)<size+PHOTO_STORAGE_RESERVE) return MOSAICO_ERROR;
    if (fwrite(bytes,1,size,c->file)!=size) return MOSAICO_ERROR;
    c->file_bytes+=(uint32_t)size;
    return MOSAICO_OK;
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
    ++c->submitted;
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
    unsigned stride=frame->bytes_per_line ? frame->bytes_per_line : frame->width*2;
    bool converted=false;
    if (frame->data && frame->pixel_format==V4L2_PIX_FMT_UYVY && frame->width>=PHOTO_CROP_EDGE
            && frame->width<=UINT32_MAX/2 && frame->height>=PHOTO_CROP_EDGE
            && stride>=frame->width*2 && !(stride&1) && frame->height<=SIZE_MAX/stride
            && frame->size>=(size_t)stride*frame->height) {
        ppa_srm_oper_config_t *t=&c->transform;
        t->in.buffer=frame->data;t->in.pic_w=stride/2;t->in.pic_h=frame->height;
        t->in.block_offset_x=((frame->width-PHOTO_CROP_EDGE)/2)&~1u;
        t->in.block_offset_y=((frame->height-PHOTO_CROP_EDGE)/2)&~1u;
        /* PPA is counterclockwise: subtract panel rotation from the BSP mount. */
        static const ppa_srm_rotation_angle_t angles[]={PPA_SRM_ROTATION_ANGLE_270,
            PPA_SRM_ROTATION_ANGLE_180,PPA_SRM_ROTATION_ANGLE_90,PPA_SRM_ROTATION_ANGLE_0};
        unsigned degrees=(unsigned)bsp_display_get_rotation();
        unsigned turn=(degrees/90)%4;
        /* Folding reverses camera yaw; PPA mirrors after rotating. */
        t->rotation_angle=angles[c->front ? (4-turn)%4 : turn];
        t->mirror_x=c->front;
        error=esp_cache_msync((void *)frame->data,frame->size,
                             ESP_CACHE_MSYNC_FLAG_DIR_M2C|ESP_CACHE_MSYNC_FLAG_INVALIDATE);
        if (error==ESP_OK) error=esp_cache_msync(c->pixels,PHOTO_BYTES,ESP_CACHE_MSYNC_FLAG_DIR_C2M);
        if (error==ESP_OK) error=ppa_do_scale_rotate_mirror(c->ppa,t);
        if (error==ESP_OK) error=esp_cache_msync(c->pixels,PHOTO_BYTES,
                                  ESP_CACHE_MSYNC_FLAG_DIR_M2C|ESP_CACHE_MSYNC_FLAG_INVALIDATE);
        converted=error==ESP_OK;
    }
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
    c->frame_leased=false;
#ifndef MOSAICO_CAMERA_HOST_TEST
    ++c->processed;
    int64_t now=esp_timer_get_time(),elapsed=now-c->stats_start_us;
    if(elapsed>=5000000) {
        uint32_t fps=(uint32_t)((uint64_t)c->processed*10000000/(uint64_t)elapsed);
        uint32_t submitted=(uint32_t)((uint64_t)c->submitted*10000000/(uint64_t)elapsed);
        ESP_LOGI("camera_perf","processed=%lu.%lu fps submitted=%lu.%lu fps",
            (unsigned long)(fps/10),(unsigned long)(fps%10),
            (unsigned long)(submitted/10),(unsigned long)(submitted%10));
        c->processed=0;c->submitted=0;c->stats_start_us=now;
    }
#endif
    return MOSAICO_OK;
}
/* Preserve the per-photo pixel expansion speed in the compact control build. */
#ifdef ESP_PLATFORM
__attribute__((optimize("O2")))
#endif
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
static void load_facing(platform_camera_t *c)
{
    nvs_handle_t handle;uint8_t front=0;
    esp_err_t error=nvs_open("cam_view",NVS_READONLY,&handle);
    if (error==ESP_OK) {error=nvs_get_u8(handle,"front",&front);nvs_close(handle);}
    if (error==ESP_OK && front>1) error=ESP_FAIL;
    if (error==ESP_OK) c->front=front!=0;
    else if (error!=ESP_ERR_NVS_NOT_FOUND) ESP_LOGW("camera_facing","Read failed: %d",error);
    ESP_LOGI("camera_facing","front=%u",(unsigned)c->front);
}
static int set_flash(void *context,uint32_t enabled)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    if (enabled>1 || !c || !c->sensor || (enabled && (!c->ready || p->closing))) return MOSAICO_ERROR;
    esp_err_t error=enabled ? mosaico_camera_flash_trigger(c->sensor) : mosaico_camera_flash_stop(c->sensor);
    return error==ESP_OK ? MOSAICO_OK : platform_error(p,"camera flash",error);
}
static int flip_camera(void *context)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    if (!c || !c->ready || p->closing) return MOSAICO_ERROR;
    if (c->frame_leased || c->sensor_frame_leased) return MOSAICO_BUSY;
    nvs_handle_t handle;
    esp_err_t error=nvs_open("cam_view",NVS_READWRITE,&handle);
    if (error==ESP_OK) {
        error=nvs_set_u8(handle,"front",!c->front);
        if (error==ESP_OK) error=nvs_commit(handle);
        nvs_close(handle);
    }
    if (error!=ESP_OK) return platform_error(p,"camera facing save",error);
    c->front=!c->front;
    ESP_LOGI("camera_facing","front=%u",(unsigned)c->front);
    return MOSAICO_OK;
}
static void camera_memory(const char *stage)
{
#ifndef MOSAICO_CAMERA_HOST_TEST
    ESP_LOGI("camera_memory","%s PSRAM free=%lu largest=%lu",stage,
        (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
        (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
#else
    (void)stage;
#endif
}
static int open_camera(void *context)
{
    app_platform_t *p=context;
    if (p->closing || !p->foreground_id[0]) return MOSAICO_ERROR;
    if (p->camera && p->camera->ready) return MOSAICO_OK;
    if (p->camera && platform_camera_close(p)!=MOSAICO_OK) return MOSAICO_ERROR;
    platform_camera_t *c=calloc(1,sizeof(*c));
    if (!c) return MOSAICO_ERROR;
    p->camera=c;load_facing(c);

    camera_memory("before open");
    /* Reserve large DVP frames before smaller render/audio allocations fragment PSRAM. */
    mosaico_camera_config_t config=MOSAICO_CAMERA_DEFAULT_CONFIG();
    config.frame_timeout_ms=30;config.width=640;config.height=480;
    c->stream_buffers=config.buffer_count;
    esp_err_t error=mosaico_camera_new(&config,&c->sensor);
    if (error==ESP_OK) error=mosaico_camera_open(c->sensor);
    if (error==ESP_OK) error=mosaico_camera_start_stream(c->sensor);
    if (error!=ESP_OK) return platform_error(p,"camera open",error);
    c->pixels=heap_caps_aligned_alloc(PHOTO_DMA_ALIGNMENT,PHOTO_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    c->pixel_capacity=c->pixels ? PHOTO_BYTES : 0;
    if (!c->pixels || c->pixel_capacity<PHOTO_BYTES) return MOSAICO_ERROR;
    const ppa_client_config_t ppa_config={.oper_type=PPA_OPERATION_SRM,.max_pending_trans_num=1};
    error=ppa_register_client(&ppa_config,&c->ppa);
    if (error!=ESP_OK) return platform_error(p,"camera PPA",error);
    ppa_srm_oper_config_t *t=&c->transform;
    t->in.block_w=t->in.block_h=PHOTO_CROP_EDGE;
    t->in.srm_cm=PPA_SRM_COLOR_MODE_YUV422_UYVY;
    t->in.yuv_range=PPA_COLOR_RANGE_LIMIT;t->in.yuv_std=PPA_COLOR_CONV_STD_RGB_YUV_BT601;
    t->out.buffer=c->pixels;t->out.buffer_size=c->pixel_capacity;
    t->out.pic_w=t->out.pic_h=PHOTO_EDGE;t->out.srm_cm=PPA_SRM_COLOR_MODE_RGB565;
    t->scale_x=t->scale_y=(float)PHOTO_EDGE/PHOTO_CROP_EDGE;
    t->mirror_y=true;t->mode=PPA_TRANS_MODE_BLOCKING;
    if (!platform_motion_camera_selected(p))
    {
        c->sound_ready=camera_sound_open(&c->sound)==ESP_OK;
        if (!c->sound_ready) platform_error(p,"shutter audio init",ESP_FAIL);
        p->camera_keys_ready=false;p->camera_keys_retry_us=0;
        mosaico_interact_keys_set_active(true);
    }
    c->stats_start_us=esp_timer_get_time();c->ready=true;return MOSAICO_OK;
}
int platform_motion_camera_capture(void *context)
{
    app_platform_t *p=context;
    platform_camera_t *c=p->camera;
    if (!platform_motion_camera_selected(p) || p->closing || !p->motion_screen_blank ||
        !c || !c->ready || !p->motion_gpio_ready) return MOSAICO_ERROR;

    /* Drain old frames across ticks so the desktop can service touch between waits. */
    if (c->motion_frames_discarded<c->stream_buffers) {
        esp_err_t error=mosaico_camera_discard_frames(c->sensor,1);
        if (error==ESP_ERR_TIMEOUT) return MOSAICO_BUSY;
        if (error!=ESP_OK) {
            c->motion_frames_discarded=0;
            return platform_error(p,"motion frame drain",error);
        }
        ++c->motion_frames_discarded;
        return MOSAICO_BUSY;
    }

    uint16_t *pixels=NULL;
    int result=take_frame(p,&pixels);
    if (result==MOSAICO_BUSY) return result;
    c->motion_frames_discarded=0;
    if (result!=MOSAICO_OK) return result;
    const uint8_t *jpeg=NULL;
    size_t size=0;
    result=encode_frame(p,pixels,&jpeg,&size);
    if (return_frame(p,pixels)!=MOSAICO_OK) return MOSAICO_ERROR;
    if (result!=MOSAICO_OK) return result;
    if (begin_file(p)!=MOSAICO_OK) return MOSAICO_ERROR;
    if (write_file(p,jpeg,size)==MOSAICO_OK && finish_file(p,1)==MOSAICO_OK) return MOSAICO_OK;
    (void)finish_file(p,0);
    return MOSAICO_ERROR;
}

static uint32_t actions(void *context)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    if(((c && c->ready) || p->photo_review) && !p->closing) {
        int64_t now=esp_timer_get_time();
        if(!p->camera_keys_ready && now>=p->camera_keys_retry_us) {
            esp_err_t error=mosaico_interact_keys_start();
            p->camera_keys_ready=error==ESP_OK;p->camera_keys_retry_us=now+KEY_RETRY_INTERVAL_US;
        }
        uint32_t keys=0;
        if(p->camera_keys_ready && mosaico_interact_keys_take(&keys)==ESP_OK) {
            if(keys&MOSAICO_INTERACT_KEY_L) {
                atomic_fetch_or(&p->app_actions,MOSAICO_ACTION_SHUTTER);
                ESP_LOGI("camera_keys","KEY_L %s",p->photo_review ? "previous" : "shutter");
            }
            if(keys&MOSAICO_INTERACT_KEY_R) {
                atomic_fetch_or(&p->app_actions,MOSAICO_ACTION_FILTER);
                ESP_LOGI("camera_keys","KEY_R %s",p->photo_review ? "next" : "filter");
            }
        }
    }
    return atomic_exchange(&p->app_actions,0);
}
int platform_camera_close(void *context)
{
    app_platform_t *p=context;platform_camera_t *c=p->camera;
    mosaico_interact_keys_set_active(false);
    if (!c) return MOSAICO_OK;
    /* Extinguish before any retryable frame/display/audio drain. */
    if (c->sensor && mosaico_camera_flash_stop(c->sensor)!=ESP_OK) return MOSAICO_BUSY;
    if (c->sensor_frame_leased) {
        if (mosaico_camera_return_frame(c->sensor,&c->sensor_frame)!=ESP_OK) return MOSAICO_BUSY;
        c->sensor_frame_leased=false;
    }
    if (c->frame_leased) return MOSAICO_BUSY;
    if (camera_sound_close(&c->sound)!=ESP_OK) return MOSAICO_BUSY;
    if (finish_file(p,0)!=MOSAICO_OK) return MOSAICO_BUSY;
    if (platform_image_close(p)!=MOSAICO_OK) return MOSAICO_BUSY;
    if (c->encoder) {
        if (jpeg_del_encoder_engine(c->encoder)!=ESP_OK) return MOSAICO_BUSY;
        c->encoder=NULL;
    }
    if (c->sensor) {
        if (mosaico_camera_del(c->sensor)!=ESP_OK) return MOSAICO_BUSY;
        c->sensor=NULL;
    }
    if (c->ppa) {
        if (ppa_unregister_client(c->ppa)!=ESP_OK) return MOSAICO_BUSY;
        c->ppa=NULL;
    }
    free(c->pixels);free(c->jpeg);free(c->encoder_pixels);free(c);p->camera=NULL;camera_memory("after close");
    atomic_store(&p->app_actions,0);
    return MOSAICO_OK;
}
void platform_camera_services(app_platform_t *p)
{
    p->media=(mosaico_media_v1){.abi=1,.size=sizeof(p->media),.context=p,
        .open_camera=open_camera,.take_frame=take_frame,.return_frame=return_frame,
        .present_frame=present_frame,.encode_frame=encode_frame,.begin_file=begin_file,
        .write_file=write_file,.finish_file=finish_file,.free_bytes=free_bytes,
        .actions=actions,.close=platform_camera_close,
        .camera_filter_count=MOSAICO_FILTER_COUNT,.flip_camera=flip_camera,.set_flash=set_flash
#ifndef MOSAICO_CAMERA_HOST_TEST
        ,.open_review=platform_photo_review_open,.poll_review=platform_photo_review_poll,
        .close_review=platform_photo_review_close,
        .review_view=platform_photo_review_view,.share_view=platform_photo_share_view,
        .delete_review=platform_photo_review_delete,.review_filename=platform_photo_review_filename,
        .open_share=platform_photo_share_open,.poll_share=platform_photo_share_poll,
        .close_share=platform_photo_share_close
#endif
    };
}
