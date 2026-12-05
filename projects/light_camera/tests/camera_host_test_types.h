#pragma once
#include "mosaico_app_v2.h"
#include "mosaico_media_v1.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
#include <time.h>
time_t camera_test_time(time_t *);
#define time camera_test_time
typedef int esp_err_t;
enum { MOSAICO_INTERACT_KEY_L=1,MOSAICO_INTERACT_KEY_R=2 };
int mosaico_interact_keys_start(void);
void mosaico_interact_keys_set_active(bool);
int mosaico_interact_keys_take(uint32_t *);
int64_t esp_timer_get_time(void);
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
enum { ESP_OK=0,ESP_FAIL=-1,ESP_ERR_TIMEOUT=263,ESP_GSP_OK=0,ESP_GSP_ERR_TIMEOUT=263,
       JPEG_ENC_ALLOC_INPUT_BUFFER,JPEG_ENC_ALLOC_OUTPUT_BUFFER,JPEG_ENCODE_IN_FORMAT_RGB888,
       JPEG_DOWN_SAMPLING_YUV420,MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2,V4L2_PIX_FMT_UYVY=44 };
enum { PPA_OPERATION_SRM, PPA_SRM_COLOR_MODE_YUV422_UYVY, PPA_SRM_COLOR_MODE_RGB565,
       PPA_COLOR_RANGE_LIMIT, PPA_COLOR_CONV_STD_RGB_YUV_BT601, PPA_TRANS_MODE_BLOCKING,
       ESP_CACHE_MSYNC_FLAG_DIR_M2C=1, ESP_CACHE_MSYNC_FLAG_INVALIDATE=2, ESP_CACHE_MSYNC_FLAG_DIR_C2M=4 };
typedef enum {PPA_SRM_ROTATION_ANGLE_0,PPA_SRM_ROTATION_ANGLE_90,PPA_SRM_ROTATION_ANGLE_180,PPA_SRM_ROTATION_ANGLE_270} ppa_srm_rotation_angle_t;
typedef void *ppa_client_handle_t;
typedef struct {int oper_type,max_pending_trans_num;} ppa_client_config_t;
typedef struct {const void *buffer;size_t buffer_size;unsigned pic_w,pic_h,block_w,block_h,block_offset_x,block_offset_y;int srm_cm,yuv_range,yuv_std;} test_ppa_picture_t;
typedef struct {test_ppa_picture_t in,out;ppa_srm_rotation_angle_t rotation_angle;float scale_x,scale_y;bool mirror_x,mirror_y;int mode;} ppa_srm_oper_config_t;
int ppa_register_client(const ppa_client_config_t *,ppa_client_handle_t *);
int ppa_unregister_client(ppa_client_handle_t);
int ppa_do_scale_rotate_mirror(ppa_client_handle_t,const ppa_srm_oper_config_t *);
int esp_cache_msync(void *,size_t,int);
int bsp_display_get_rotation(void);
typedef void *esp_codec_dev_handle_t;
enum {ESP_CODEC_DEV_OK=0};
typedef struct {unsigned sample_rate,bits_per_sample,channel,channel_mask;} esp_codec_dev_sample_info_t;
esp_codec_dev_handle_t bsp_audio_codec_speaker_init(void);
int esp_codec_dev_open(esp_codec_dev_handle_t,esp_codec_dev_sample_info_t *);
int esp_codec_dev_set_out_vol(esp_codec_dev_handle_t,int);
int esp_codec_dev_set_out_mute(esp_codec_dev_handle_t,bool);
int esp_codec_dev_write(esp_codec_dev_handle_t,void *,int);
int esp_codec_dev_close(esp_codec_dev_handle_t);
typedef int esp_gsp_err_t;
typedef struct platform_camera platform_camera_t;
typedef void *mosaico_camera_handle_t;
typedef void *jpeg_encoder_handle_t;
typedef struct { unsigned frame_timeout_ms,width,height,buffer_count; } mosaico_camera_config_t;
#define MOSAICO_CAMERA_DEFAULT_CONFIG() { .frame_timeout_ms=30, .buffer_count=2 }
typedef struct { const void *data;size_t size;unsigned width,height,bytes_per_line,pixel_format; } mosaico_camera_frame_t;
typedef struct { unsigned timeout_ms; } jpeg_encode_engine_cfg_t;
typedef struct { unsigned buffer_direction; } jpeg_encode_memory_alloc_cfg_t;
typedef struct { unsigned width,height,src_type,sub_sample,image_quality;bool pixel_reverse; } jpeg_encode_cfg_t;
typedef struct { uint8_t *bytes;size_t capacity;atomic_bool borrowed; } platform_rgb_t;
typedef struct {
    mosaico_media_v1 media;platform_camera_t *camera;uint32_t photo_saved;
    void *photo_review;bool camera_keys_ready;int64_t camera_keys_retry_us;
    char foreground_id[49];atomic_uint app_actions;
    platform_rgb_t rgb[2];void *ui;uint16_t canvas_bind,visible_bind;
    bool closing,canvas_active,canvas_visible;
    bool motion_screen_blank,motion_gpio_ready;
} app_platform_t;
extern const char *camera_test_root;
#define APP_STORAGE_ROOT camera_test_root
int platform_camera_close(void *);
void platform_camera_services(app_platform_t *);
int platform_image_close(app_platform_t *);
int platform_error(app_platform_t *,const char *,int);
int esp_littlefs_info(const char *,size_t *,size_t *);
void *heap_caps_aligned_alloc(size_t,size_t,unsigned);
void *heap_caps_malloc(size_t,unsigned);
int esp_gsp_canvas_try_push(void *,uint16_t,const void *,size_t,void (*)(void *),void *);
int mosaico_camera_new(const mosaico_camera_config_t *,mosaico_camera_handle_t *);
int mosaico_camera_open(mosaico_camera_handle_t);
int mosaico_camera_start_stream(mosaico_camera_handle_t);
int mosaico_camera_get_frame(mosaico_camera_handle_t,mosaico_camera_frame_t *);
int mosaico_camera_discard_frames(mosaico_camera_handle_t,uint32_t);
bool platform_motion_camera_selected(const app_platform_t *);
int platform_motion_camera_capture(void *);
int mosaico_camera_return_frame(mosaico_camera_handle_t,const mosaico_camera_frame_t *);
int mosaico_camera_del(mosaico_camera_handle_t);
int mosaico_camera_flash_trigger(mosaico_camera_handle_t);
int mosaico_camera_flash_stop(mosaico_camera_handle_t);
void *jpeg_alloc_encoder_mem(size_t,const jpeg_encode_memory_alloc_cfg_t *,size_t *);
int jpeg_new_encoder_engine(const jpeg_encode_engine_cfg_t *,jpeg_encoder_handle_t *);
int jpeg_del_encoder_engine(jpeg_encoder_handle_t);
int jpeg_encoder_process(jpeg_encoder_handle_t,const jpeg_encode_cfg_t *,const uint8_t *,uint32_t,uint8_t *,uint32_t,uint32_t *);

typedef unsigned nvs_handle_t;
enum { NVS_READONLY,NVS_READWRITE,ESP_ERR_NVS_NOT_FOUND=4354 };
int nvs_open(const char *,int,nvs_handle_t *);
int nvs_get_u8(nvs_handle_t,const char *,uint8_t *);
int nvs_set_u8(nvs_handle_t,const char *,uint8_t);
int nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);

int platform_photo_share_view(void *,mosaico_photo_share_view *);
int platform_photo_review_view(void *,mosaico_photo_review_view *);
