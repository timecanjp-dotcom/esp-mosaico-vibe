#pragma once
#include "mosaico_ui_v1.h"
#include "mosaico_app_v2.h"
#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stddef.h>
typedef void *esp_gsp_handle_t;
typedef int esp_err_t;
typedef int esp_gsp_err_t;
enum {ESP_OK=0,ESP_FAIL=-1,ESP_GSP_OK=0,ESP_GSP_ERR_TIMEOUT=1,ESP_GSP_EVENT_CALL=2,pdTRUE=1,MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2};
enum {ESP_GSP_ERR_NOT_FOUND=0x105};
typedef struct esp_gsp_deployable_bundle esp_gsp_deployable_bundle_t;
typedef struct {const void *bundle;size_t bundle_size;bool disable_swipe;bool has_directory;} esp_gsp_config_t;
#define ESP_GSP_CONFIG_INIT() ((esp_gsp_config_t){0})
typedef struct {uint16_t action_id;int type;} esp_gsp_event_t;
typedef struct {unsigned unused;} app_navigation_t;
typedef enum {APP_TOUCH_DOWN,APP_TOUCH_MOVE,APP_TOUCH_UP} app_touch_phase_t;
typedef struct app_orientation {void *ui;bool paused,locked;} app_orientation_t;
typedef struct session esp_gsp_esp_lcd_session_t;
typedef struct queue *QueueHandle_t;
typedef struct platform_ui platform_ui_t;
typedef struct {
    char foreground_id[49];
    mosaico_ui_v1 ui_service;platform_ui_t *scene;app_orientation_t *orientation;
    bool (*return_home)(void *);esp_gsp_err_t (*prepare_hub)(void *);void *ui_owner;
    void *ui;uint16_t canvas_bind,visible_bind;bool closing,canvas_visible;
} app_platform_t;
void *heap_caps_aligned_alloc(size_t,size_t,unsigned);
QueueHandle_t xQueueCreate(unsigned,size_t);
int xQueueSend(QueueHandle_t,const void *,unsigned);
int xQueueReceive(QueueHandle_t,void *,unsigned);
void vQueueDelete(QueueHandle_t);
esp_gsp_err_t esp_gsp_deployable_bundle_open(const void *,size_t,bool,esp_gsp_deployable_bundle_t **);
esp_gsp_err_t esp_gsp_deployable_bundle_make_config(const esp_gsp_deployable_bundle_t *,esp_gsp_config_t *);
void esp_gsp_deployable_bundle_close(esp_gsp_deployable_bundle_t *);
int platform_image_close(app_platform_t *);
esp_err_t app_orientation_set_ui(app_orientation_t *,void *,bool);
void app_orientation_touch(app_orientation_t *,bool);
bool app_navigation_touch(app_navigation_t *,app_touch_phase_t,int,int,unsigned,uint64_t);
int64_t esp_timer_get_time(void);
esp_gsp_err_t esp_gsp_on_event(void *,void (*)(void *,const esp_gsp_event_t *,void *),void *);
esp_gsp_err_t esp_gsp_set_pointer_observer(void *,void (*)(void *,int,int,bool,void *),void *);
esp_gsp_err_t esp_gsp_get_visible(void *,uint16_t,bool *);
esp_gsp_err_t esp_gsp_set_visible(void *,uint16_t,bool);
esp_gsp_err_t esp_gsp_set_text(void *,uint16_t,const char *);
esp_gsp_err_t esp_gsp_component_set_position(void *,uint32_t,int32_t,int32_t);
esp_gsp_err_t esp_gsp_flush(void *,unsigned);
esp_err_t esp_gsp_esp_lcd_suspend(void *,esp_gsp_esp_lcd_session_t **);
esp_err_t esp_gsp_esp_lcd_start_on_session_prepared(esp_gsp_esp_lcd_session_t *,const esp_gsp_config_t *,void (*)(void *,void *),void *,void **);
esp_err_t esp_gsp_esp_lcd_resume(esp_gsp_esp_lcd_session_t *,void *,void **);
int platform_error(app_platform_t *,const char *,int);
void platform_ui_services(app_platform_t *);
int platform_ui_close(void *);
#define ESP_LOGI(...) ((void)0)

enum {ESP_GSP_FIELD_IDLE_POLL_MS=59,ESP_GSP_CONFIG_SET_OK=0};
static inline int esp_gsp_config_set(esp_gsp_config_t *c,int field,uint64_t value)
{(void)c;return field==ESP_GSP_FIELD_IDLE_POLL_MS && value==10 ? 0 : -1;}
