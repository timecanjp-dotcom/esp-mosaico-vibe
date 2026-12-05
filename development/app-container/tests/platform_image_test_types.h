#pragma once
#include "mosaico_platform_v1.h"
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
enum { ESP_OK=0,ESP_GSP_OK=0,ESP_GSP_ERR_TIMEOUT=-2,
    JPEG_DEC_ALLOC_INPUT_BUFFER=1,JPEG_DEC_ALLOC_OUTPUT_BUFFER=2,
    JPEG_DECODE_OUT_FORMAT_RGB565=1,JPEG_DEC_RGB_ELEMENT_ORDER_RGB=1,JPEG_YUV_RGB_CONV_STD_BT601=1,
    PLATFORM_MAX_BYTES=262144,PLATFORM_RGB_BYTES=480*480*2 };
typedef int esp_gsp_err_t;
typedef void *jpeg_decoder_handle_t;
typedef struct { int timeout_ms; } jpeg_decode_engine_cfg_t;
typedef struct { int buffer_direction; } jpeg_decode_memory_alloc_cfg_t;
typedef struct { unsigned width,height; } jpeg_decode_picture_info_t;
typedef struct { int output_format,rgb_order,conv_std; } jpeg_decode_cfg_t;
typedef struct { uint8_t *bytes;size_t capacity;atomic_bool borrowed; } platform_rgb_t;
typedef struct {
    void *ui,*photo_review;uint16_t canvas_bind,visible_bind;
    jpeg_decoder_handle_t decoder;uint8_t *jpeg_input;platform_rgb_t rgb[2];
    bool closing,canvas_active,canvas_visible;
} app_platform_t;
int jpeg_new_decoder_engine(const jpeg_decode_engine_cfg_t *,jpeg_decoder_handle_t *);
void *jpeg_alloc_decoder_mem(size_t,const jpeg_decode_memory_alloc_cfg_t *,size_t *);
int jpeg_decoder_get_info(const uint8_t *,uint32_t,jpeg_decode_picture_info_t *);
int jpeg_decoder_process(jpeg_decoder_handle_t,const jpeg_decode_cfg_t *,const uint8_t *,uint32_t,uint8_t *,size_t,uint32_t *);
int jpeg_del_decoder_engine(jpeg_decoder_handle_t);
int esp_gsp_canvas_try_push(void *,uint16_t,const void *,size_t,void (*)(void *),void *);
int esp_gsp_set_visible(void *,uint16_t,bool);
int esp_gsp_canvas_stop(void *,uint16_t);
int esp_gsp_flush(void *,uint32_t);
int64_t esp_timer_get_time(void);
int platform_present_jpeg(void *,const uint8_t *,size_t,mosaico_image_timing *);
int platform_image_close(app_platform_t *);
