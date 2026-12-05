#include "platform_internal.h"
#include "platform_pixels.h"
#include "mosaico_app_v2.h"
#include "esp_timer.h"
#include <stdlib.h>
#include <string.h>

static void released(void *context)
{
    platform_rgb_t *rgb=context;
    atomic_store(&rgb->borrowed,false);
}
static int prepare(app_platform_t *p)
{
    if (!p->decoder) {
        const jpeg_decode_engine_cfg_t config={.timeout_ms=1000};
        if (jpeg_new_decoder_engine(&config,&p->decoder)!=ESP_OK) return MOSAICO_ERROR;
    }
    if (!p->jpeg_input) {
        size_t capacity=0;
        const jpeg_decode_memory_alloc_cfg_t config={.buffer_direction=JPEG_DEC_ALLOC_INPUT_BUFFER};
        p->jpeg_input=jpeg_alloc_decoder_mem(PLATFORM_MAX_BYTES,&config,&capacity);
        if (!p->jpeg_input || capacity<PLATFORM_MAX_BYTES) return MOSAICO_ERROR;
    }
    for (unsigned i=0;i<2;++i) if (!p->rgb[i].bytes) {
        const jpeg_decode_memory_alloc_cfg_t config={.buffer_direction=JPEG_DEC_ALLOC_OUTPUT_BUFFER};
        p->rgb[i].bytes=jpeg_alloc_decoder_mem(PLATFORM_RGB_BYTES,&config,&p->rgb[i].capacity);
        if (!p->rgb[i].bytes || p->rgb[i].capacity<PLATFORM_RGB_BYTES) return MOSAICO_ERROR;
    }
    return MOSAICO_OK;
}
int platform_present_jpeg(void *context,const uint8_t *bytes,size_t size,mosaico_image_timing *timing)
{
    app_platform_t *p=context;
    if (p->closing || !bytes || !timing || size<4 || size>PLATFORM_MAX_BYTES
            || bytes[0]!=0xff || bytes[1]!=0xd8 || bytes[size-2]!=0xff || bytes[size-1]!=0xd9)
        return MOSAICO_ERROR;
    if (prepare(p)!=MOSAICO_OK) return MOSAICO_ERROR;
    platform_rgb_t *rgb=NULL;
    for (unsigned i=0;i<2;++i)
        if (!atomic_load(&p->rgb[i].borrowed)) { rgb=&p->rgb[i];break; }
    if (!rgb) return MOSAICO_BUSY;
    memcpy(p->jpeg_input,bytes,size);
    jpeg_decode_picture_info_t info;
    if (jpeg_decoder_get_info(p->jpeg_input,(uint32_t)size,&info)!=ESP_OK
            || info.width!=info.height || (info.width!=240 && info.width!=480))
        return MOSAICO_ERROR;
    const jpeg_decode_cfg_t config={.output_format=JPEG_DECODE_OUT_FORMAT_RGB565,
        .rgb_order=JPEG_DEC_RGB_ELEMENT_ORDER_RGB,.conv_std=JPEG_YUV_RGB_CONV_STD_BT601};
    uint32_t decoded=0;
    int64_t begin=esp_timer_get_time();
    if (jpeg_decoder_process(p->decoder,&config,p->jpeg_input,(uint32_t)size,
                            rgb->bytes,rgb->capacity,&decoded)!=ESP_OK
            || decoded!=(uint32_t)info.width*info.height*2) return MOSAICO_ERROR;
    timing->decode_us=(uint32_t)(esp_timer_get_time()-begin);begin=esp_timer_get_time();
    platform_native_pixels((uint16_t *)rgb->bytes,info.width);
    if (p->photo_review) platform_review_pixels((uint16_t *)rgb->bytes);
    timing->scale_us=(uint32_t)(esp_timer_get_time()-begin);begin=esp_timer_get_time();
    atomic_store(&rgb->borrowed,true);
    esp_gsp_err_t result=esp_gsp_canvas_try_push(p->ui,p->canvas_bind,rgb->bytes,480*2,released,rgb);
    if (result!=ESP_GSP_OK) {
        atomic_store(&rgb->borrowed,false);
        return result==ESP_GSP_ERR_TIMEOUT ? MOSAICO_BUSY : MOSAICO_ERROR;
    }
    p->canvas_active=true;
    result=ESP_GSP_OK;
    if (!p->canvas_visible) {
        result=esp_gsp_set_visible(p->ui,p->visible_bind,true);
        if (result==ESP_GSP_OK) p->canvas_visible=true;
    }
    timing->submit_us=(uint32_t)(esp_timer_get_time()-begin);
    return result==ESP_GSP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}
int platform_image_close(app_platform_t *p)
{
    if (p->canvas_visible) {
        if (esp_gsp_set_visible(p->ui,p->visible_bind,false)!=ESP_GSP_OK) return MOSAICO_BUSY;
        p->canvas_visible=false;
    }
    if (p->canvas_active) {
        if (esp_gsp_canvas_stop(p->ui,p->canvas_bind)!=ESP_GSP_OK
                || esp_gsp_flush(p->ui,2000)!=ESP_GSP_OK) return MOSAICO_BUSY;
        p->canvas_active=false;
        p->canvas_visible=false;
    }
    for (unsigned i=0;i<2;++i) if (atomic_load(&p->rgb[i].borrowed)) return MOSAICO_BUSY;
    if (p->decoder) {
        if (jpeg_del_decoder_engine(p->decoder)!=ESP_OK) return MOSAICO_BUSY;
        p->decoder=NULL;
    }
    free(p->jpeg_input);p->jpeg_input=NULL;
    for (unsigned i=0;i<2;++i) {
        free(p->rgb[i].bytes);p->rgb[i].bytes=NULL;p->rgb[i].capacity=0;
    }
    return MOSAICO_OK;
}
