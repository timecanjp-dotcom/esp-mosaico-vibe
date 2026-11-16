#include "camera_host_test_types.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
const char *camera_test_root;
static size_t available=2000000;
static bool fail_open,fail_return,fail_fence,fail_alloc,fail_submit,fail_encode;
static unsigned sensors,encoders,returned;
static void (*callbacks[2])(void *);
static void *contexts[2];
static const uint8_t uyvy[]={90,81,240,81,90,81,240,81};
int platform_error(app_platform_t *p,const char *stage,int e) { (void)p;(void)stage;(void)e;return MOSAICO_ERROR; }
int esp_littlefs_info(const char *label,size_t *total,size_t *used)
{ assert(!strcmp(label,"app_store"));*total=4000000;*used=*total-available;return 0; }
void *heap_caps_aligned_alloc(size_t alignment,size_t size,unsigned flags)
{ (void)alignment;(void)flags;return fail_alloc ? NULL : malloc(size); }
int esp_gsp_canvas_try_push(void *ui,uint16_t bind,const void *pixels,size_t stride,void (*release)(void *),void *context)
{
    (void)ui;(void)bind;assert(pixels && stride==960);if(fail_submit)return ESP_GSP_ERR_TIMEOUT;
    for(unsigned i=0;i<2;++i)if(!callbacks[i]){callbacks[i]=release;contexts[i]=context;return 0;}
    assert(!"overwritten outstanding display frame");return -1;
}
int platform_image_close(app_platform_t *p)
{
    if(fail_fence)return MOSAICO_BUSY;
    for(unsigned i=0;i<2;++i){if(callbacks[i]){callbacks[i](contexts[i]);callbacks[i]=NULL;}
        free(p->rgb[i].bytes);p->rgb[i].bytes=NULL;p->rgb[i].capacity=0;}
    p->canvas_active=false;p->canvas_visible=false;return 0;
}
int app_shell_camera_hide(void *ui) { (void)ui;return 0; }
int app_shell_camera_view(void *ui,const mosaico_camera_view *view) { (void)ui;(void)view;return 0; }
int mosaico_camera_new(const mosaico_camera_config_t *config,mosaico_camera_handle_t *out)
{ assert(config->frame_timeout_ms==30);*out=malloc(1);++sensors;return 0; }
int mosaico_camera_open(mosaico_camera_handle_t h) { assert(h);return fail_open ? ESP_FAIL : 0; }
int mosaico_camera_start_stream(mosaico_camera_handle_t h) { assert(h);return 0; }
int mosaico_camera_get_frame(mosaico_camera_handle_t h,mosaico_camera_frame_t *frame)
{ assert(h);*frame=(mosaico_camera_frame_t){.data=uyvy,.size=8,.width=2,.height=2,.bytes_per_line=4,.pixel_format=V4L2_PIX_FMT_UYVY};return 0; }
int mosaico_camera_return_frame(mosaico_camera_handle_t h,const mosaico_camera_frame_t *frame)
{ assert(h && frame->data==uyvy);if(fail_return)return ESP_FAIL;++returned;return 0; }
int mosaico_camera_del(mosaico_camera_handle_t h) { assert(h && sensors);free(h);--sensors;return 0; }
void *jpeg_alloc_encoder_mem(size_t size,const jpeg_encode_memory_alloc_cfg_t *config,size_t *capacity)
{ (void)config;*capacity=size;return fail_alloc ? NULL : malloc(size); }
int jpeg_new_encoder_engine(const jpeg_encode_engine_cfg_t *config,jpeg_encoder_handle_t *out)
{ assert(config->timeout_ms==1000);*out=malloc(1);++encoders;return 0; }
int jpeg_del_encoder_engine(jpeg_encoder_handle_t h) { assert(h && encoders);free(h);--encoders;return 0; }
int jpeg_encoder_process(jpeg_encoder_handle_t h,const jpeg_encode_cfg_t *config,const uint8_t *pixels,uint32_t length,uint8_t *out,uint32_t capacity,uint32_t *size)
{ assert(h && config->width==480 && config->height==480 && pixels && length==480*480*3 && capacity>=262144);
  assert(pixels[0]<8 && pixels[1]<8 && pixels[2]>245);
  if(fail_encode)return ESP_FAIL;out[0]=0xff;out[1]=0xd8;out[2]=0xff;out[3]=0xd9;*size=4;return 0; }
int main(void)
{
    char temporary[]="/tmp/mosaico-camera-XXXXXX";camera_test_root=mkdtemp(temporary);assert(camera_test_root);
    char path[112];snprintf(path,sizeof(path),"%s/light_camera",camera_test_root);assert(mkdir(path,0700)==0);
    app_platform_t *p=calloc(1,sizeof(*p));assert(p);strcpy(p->foreground_id,"light_camera");
    platform_camera_services(p);mosaico_media_v1 *m=&p->media;
    assert(m->open_camera(p)==0 && sensors==1);
    uint16_t *pixels=NULL;assert(m->take_frame(p,&pixels)==0 && returned==1);
    assert(m->take_frame(p,&pixels)==MOSAICO_ERROR);
    assert(m->close(p)==MOSAICO_BUSY && sensors==1);
    assert(m->present_frame(p,pixels)==0);assert(m->present_frame(p,pixels)==0);
    assert(m->present_frame(p,pixels)==MOSAICO_BUSY);
    const uint8_t *jpeg=NULL;size_t size=0;
    assert(m->encode_frame(p,pixels,&jpeg,&size)==0 && size==4);
    assert(m->begin_file(p)==0 && m->write_file(p,jpeg,size)==0 && m->finish_file(p,1)==0);
    snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000001.jpg",camera_test_root);
    struct stat st;assert(stat(path,&st)==0 && st.st_size==4);
    assert(m->return_frame(p,pixels)==0);
    fail_fence=true;assert(m->close(p)==MOSAICO_BUSY && sensors==1 && encoders==1);
    fail_fence=false;assert(m->close(p)==0 && sensors==0 && encoders==0 && !p->camera);
    fail_open=true;assert(m->open_camera(p)==MOSAICO_ERROR && sensors==1);
    assert(m->close(p)==0 && sensors==0);fail_open=false;
    fail_alloc=true;assert(m->open_camera(p)==MOSAICO_ERROR && !sensors);
    assert(m->close(p)==0);fail_alloc=false;
    assert(m->open_camera(p)==0);fail_return=true;
    assert(m->take_frame(p,&pixels)==MOSAICO_ERROR);assert(m->close(p)==MOSAICO_BUSY && sensors==1);
    fail_return=false;assert(m->close(p)==0 && sensors==0);
    assert(m->open_camera(p)==0);available=1;assert(m->begin_file(p)==MOSAICO_ERROR);available=2000000;
    assert(m->begin_file(p)==0 && m->write_file(p,"test",4)==0 && m->finish_file(p,0)==0);
    snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000002.jpg.part",camera_test_root);
    assert(stat(path,&st)==0 && st.st_size==4);assert(m->close(p)==0);
    assert(m->open_camera(p)==0);assert(m->begin_file(p)==0);
    assert(m->write_file(p,"more",4)==0 && m->finish_file(p,1)==0);
    snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000003.jpg",camera_test_root);assert(stat(path,&st)==0);
    assert(m->close(p)==0 && sensors==0 && encoders==0);
    /* Remove only files this test created in its unique temporary directory. */
    unlink(path);snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000002.jpg.part",camera_test_root);unlink(path);
    snprintf(path,sizeof(path),"%s/light_camera/data/IMG_00000001.jpg",camera_test_root);unlink(path);
    snprintf(path,sizeof(path),"%s/light_camera/data",camera_test_root);rmdir(path);
    snprintf(path,sizeof(path),"%s/light_camera",camera_test_root);rmdir(path);rmdir(camera_test_root);free(p);
    puts("camera host: leases, display fences, failed starts, real file publication, non-overwrite and space checks passed");
}
