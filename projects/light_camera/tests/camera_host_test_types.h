#pragma once
#include "mosaico_app_v2.h"
#include "mosaico_media_v1.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
typedef int esp_err_t;
enum { ESP_OK=0,ESP_FAIL=-1,ESP_ERR_TIMEOUT=263,ESP_GSP_OK=0,ESP_GSP_ERR_TIMEOUT=263,
       JPEG_ENC_ALLOC_INPUT_BUFFER,JPEG_ENC_ALLOC_OUTPUT_BUFFER,JPEG_ENCODE_IN_FORMAT_RGB888,
       JPEG_DOWN_SAMPLING_YUV420,MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2,V4L2_PIX_FMT_UYVY=44 };
typedef int esp_gsp_err_t;
typedef struct platform_camera platform_camera_t;
typedef void *mosaico_camera_handle_t;
typedef void *jpeg_encoder_handle_t;
typedef struct { unsigned frame_timeout_ms; } mosaico_camera_config_t;
#define MOSAICO_CAMERA_DEFAULT_CONFIG() { .frame_timeout_ms=30 }
typedef struct { const void *data;size_t size;unsigned width,height,bytes_per_line,pixel_format; } mosaico_camera_frame_t;
typedef struct { unsigned timeout_ms; } jpeg_encode_engine_cfg_t;
typedef struct { unsigned buffer_direction; } jpeg_encode_memory_alloc_cfg_t;
typedef struct { unsigned width,height,src_type,sub_sample,image_quality;bool pixel_reverse; } jpeg_encode_cfg_t;
typedef struct { uint8_t *bytes;size_t capacity;atomic_bool borrowed; } platform_rgb_t;
typedef struct {
    mosaico_media_v1 media;platform_camera_t *camera;
    char foreground_id[49];atomic_uint app_actions;
    platform_rgb_t rgb[2];void *ui;uint16_t canvas_bind,visible_bind;
    bool closing,canvas_active,canvas_visible;
} app_platform_t;
extern const char *camera_test_root;
#define APP_STORAGE_ROOT camera_test_root
int platform_camera_close(void *);
void platform_camera_services(app_platform_t *);
int platform_image_close(app_platform_t *);
int platform_error(app_platform_t *,const char *,int);
int esp_littlefs_info(const char *,size_t *,size_t *);
void *heap_caps_aligned_alloc(size_t,size_t,unsigned);
int esp_gsp_canvas_try_push(void *,uint16_t,const void *,size_t,void (*)(void *),void *);
int app_shell_camera_hide(void *);
int app_shell_camera_view(void *,const mosaico_camera_view *);
int mosaico_camera_new(const mosaico_camera_config_t *,mosaico_camera_handle_t *);
int mosaico_camera_open(mosaico_camera_handle_t);
int mosaico_camera_start_stream(mosaico_camera_handle_t);
int mosaico_camera_get_frame(mosaico_camera_handle_t,mosaico_camera_frame_t *);
int mosaico_camera_return_frame(mosaico_camera_handle_t,const mosaico_camera_frame_t *);
int mosaico_camera_del(mosaico_camera_handle_t);
void *jpeg_alloc_encoder_mem(size_t,const jpeg_encode_memory_alloc_cfg_t *,size_t *);
int jpeg_new_encoder_engine(const jpeg_encode_engine_cfg_t *,jpeg_encoder_handle_t *);
int jpeg_del_encoder_engine(jpeg_encoder_handle_t);
int jpeg_encoder_process(jpeg_encoder_handle_t,const jpeg_encode_cfg_t *,const uint8_t *,uint32_t,uint8_t *,uint32_t,uint32_t *);
