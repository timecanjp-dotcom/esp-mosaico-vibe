#include "platform_image_test_types.h"
#include "mosaico_app_v2.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
static void (*release_callbacks[2])(void *);
static void *release_contexts[2];
static int fail_flush,fail_submit,allocations,fail_allocation,decoders,decodes;
int jpeg_new_decoder_engine(const jpeg_decode_engine_cfg_t *cfg,jpeg_decoder_handle_t *out)
{ assert(cfg->timeout_ms==1000);*out=malloc(1);assert(*out);++decoders;return 0; }
void *jpeg_alloc_decoder_mem(size_t size,const jpeg_decode_memory_alloc_cfg_t *cfg,size_t *capacity)
{ (void)cfg;*capacity=size;if(++allocations==fail_allocation)return NULL;return malloc(size); }
int jpeg_decoder_get_info(const uint8_t *bytes,uint32_t size,jpeg_decode_picture_info_t *info)
{ (void)bytes;assert(size==4);info->width=240;info->height=240;return 0; }
int jpeg_decoder_process(jpeg_decoder_handle_t h,const jpeg_decode_cfg_t *c,const uint8_t *in,
    uint32_t n,uint8_t *out,size_t capacity,uint32_t *decoded)
{ (void)c;(void)in;assert(h&&n==4&&capacity>=PLATFORM_RGB_BYTES);memset(out,0,240*240*2);*decoded=240*240*2;++decodes;return 0; }
int jpeg_del_decoder_engine(jpeg_decoder_handle_t h)
{ assert(h);--decoders;free(h);return 0; }
int esp_gsp_canvas_try_push(void *ui,uint16_t bind,const void *pixels,size_t stride,void (*release)(void *),void *ctx)
{
    (void)ui;(void)bind;assert(pixels && stride==960);
    if(fail_submit)return ESP_GSP_ERR_TIMEOUT;
    for(unsigned i=0;i<2;++i)if(!release_callbacks[i]){
        release_callbacks[i]=release;release_contexts[i]=ctx;return 0;
    }
    assert(!"more than two borrowed producer buffers");return -1;
}
int esp_gsp_set_visible(void *ui,uint16_t bind,bool visible)
{ (void)ui;(void)bind;(void)visible;return 0; }
int esp_gsp_canvas_stop(void *ui,uint16_t bind) { (void)ui;(void)bind;return 0; }
int esp_gsp_flush(void *ui,uint32_t ms)
{
    (void)ui;assert(ms==2000);if(fail_flush)return -1;
    for(unsigned i=0;i<2;++i)if(release_callbacks[i]){
        release_callbacks[i](release_contexts[i]);release_callbacks[i]=NULL;
    }
    return 0;
}
int64_t esp_timer_get_time(void) { static int64_t tick;return ++tick; }
int main(void)
{
    app_platform_t p={0};mosaico_image_timing timing={0};
    const uint8_t jpeg[]={0xff,0xd8,0xff,0xd9};
    assert(platform_present_jpeg(&p,jpeg,4,&timing)==0);
    assert(platform_present_jpeg(&p,jpeg,4,&timing)==0);
    assert(atomic_load(&p.rgb[0].borrowed) && atomic_load(&p.rgb[1].borrowed));
    assert(platform_present_jpeg(&p,jpeg,4,&timing)==MOSAICO_BUSY && decodes==2);
    fail_flush=1;
    assert(platform_image_close(&p)==MOSAICO_BUSY && decoders==1 && p.rgb[0].bytes);
    fail_flush=0;
    assert(platform_image_close(&p)==0 && decoders==0 && !p.rgb[0].bytes && !p.jpeg_input);
    fail_submit=1;
    assert(platform_present_jpeg(&p,jpeg,4,&timing)==MOSAICO_BUSY);
    assert(!atomic_load(&p.rgb[0].borrowed));
    assert(platform_image_close(&p)==0 && decoders==0);
    fail_submit=0;fail_allocation=allocations+2;
    assert(platform_present_jpeg(&p,jpeg,4,&timing)==MOSAICO_ERROR);
    assert(platform_image_close(&p)==0 && decoders==0);
    fail_allocation=0;p.photo_review=&p;
    assert(platform_present_jpeg(&p,jpeg,4,&timing)==0);
    assert(platform_image_close(&p)==0 && decoders==0);
    puts("Canvas driver: borrowed-frame exclusion, delayed release, failed submit/allocation and reopen passed");
    return 0;
}
