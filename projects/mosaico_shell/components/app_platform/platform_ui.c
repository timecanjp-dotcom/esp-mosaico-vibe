#ifdef MOSAICO_UI_HOST_TEST
#include "platform_ui_test_types.h"
#else
#include "platform_internal.h"
#include "esp_gsp_deployable.h"
#include "app_navigation.h"
#include "esp_gsp_esp_lcd.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_log.h"
#endif
#include <stdlib.h>
#include <string.h>

enum { UI_MAX_BYTES=2*1024*1024,UI_EVENTS=16,UI_TEXT_BYTES=512,UI_FENCE_MS=2000 };
struct platform_ui {
    app_platform_t *platform;
    esp_gsp_handle_t hub,app;
    esp_gsp_esp_lcd_session_t *session;
    esp_gsp_deployable_bundle_t *bundle;
    esp_gsp_config_t config;
    mosaico_ui_config_v1 requested;
    uint16_t hub_canvas,hub_visible;
    uint8_t *bytes;
    QueueHandle_t events;
    app_navigation_t navigation;
    atomic_bool overflow;
    bool pressed;
    esp_gsp_err_t prepare_error;
};
static int ui_result(esp_gsp_err_t result)
{return result==ESP_GSP_OK ? MOSAICO_OK : result==ESP_GSP_ERR_TIMEOUT ? MOSAICO_BUSY : MOSAICO_ERROR;}
static void event(esp_gsp_handle_t ui,const esp_gsp_event_t *event,void *context)
{
    (void)ui;platform_ui_t *s=context;app_platform_t *p=s->platform;
    if(event->type!=ESP_GSP_EVENT_CALL)return;
    if(event->action_id==s->requested.home_action) {p->return_home(p->ui_owner);return;}
    if(xQueueSend(s->events,&event->action_id,0)!=pdTRUE)atomic_store(&s->overflow,true);
}
static void pointer(esp_gsp_handle_t ui,int32_t x,int32_t y,bool pressed,void *context)
{
    (void)ui;platform_ui_t *s=context;app_platform_t *p=s->platform;
    app_orientation_touch(p->orientation,pressed);
    app_touch_phase_t phase=pressed ? (s->pressed ? APP_TOUCH_MOVE : APP_TOUCH_DOWN) : APP_TOUCH_UP;
    s->pressed=pressed;
    if(app_navigation_touch(&s->navigation,phase,x,y,pressed ? 1 : 0,(uint64_t)esp_timer_get_time()/1000))
        p->return_home(p->ui_owner);
}
static void prepare(esp_gsp_handle_t ui,void *context)
{
    platform_ui_t *s=context;s->app=ui;
    s->prepare_error=esp_gsp_on_event(ui,event,s);
    if(s->prepare_error==ESP_GSP_OK)s->prepare_error=esp_gsp_set_pointer_observer(ui,pointer,s);
    if(s->prepare_error==ESP_GSP_OK) {
        bool visible;s->prepare_error=esp_gsp_get_visible(ui,s->requested.visible_bind,&visible);
    }
}
static int open_ui(void *context,const mosaico_ui_config_v1 *config)
{
    app_platform_t *p=context;
    if(!config || config->size<sizeof(*config) || !config->bundle || config->bundle_size<64
        || config->bundle_size>UI_MAX_BYTES || config->reserved || p->scene || p->closing
        || !p->orientation || !p->return_home || !p->prepare_hub)return MOSAICO_ERROR;
    platform_ui_t *s=calloc(1,sizeof(*s));if(!s)return MOSAICO_ERROR;
    p->scene=s;s->platform=p;s->requested=*config;s->hub=p->ui;
    s->hub_canvas=p->canvas_bind;s->hub_visible=p->visible_bind;
    atomic_init(&s->overflow,false);
    s->bytes=heap_caps_aligned_alloc(64,config->bundle_size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    s->events=xQueueCreate(UI_EVENTS,sizeof(uint16_t));
    if(!s->bytes || !s->events)return MOSAICO_ERROR;
    memcpy(s->bytes,config->bundle,config->bundle_size);
    esp_gsp_err_t bundle_error=esp_gsp_deployable_bundle_open(
        s->bytes,config->bundle_size,true,&s->bundle);
    if(bundle_error==ESP_GSP_OK) {
        bundle_error=esp_gsp_deployable_bundle_make_config(s->bundle,&s->config);
        if(bundle_error!=ESP_GSP_OK)return platform_error(p,"configure App bundle",bundle_error);
    } else if(bundle_error==ESP_GSP_ERR_NOT_FOUND) {
        /* Older bundles use bind IDs only and omit the component directory. */
        s->config=ESP_GSP_CONFIG_INIT();
        s->config.bundle=s->bytes;
        s->config.bundle_size=config->bundle_size;
    } else {
        return platform_error(p,"open App bundle",bundle_error);
    }
    s->config.disable_swipe=true;
    /* Keep Canvas video responsive without requiring touch or animation. */
    if(esp_gsp_config_set(&s->config,ESP_GSP_FIELD_IDLE_POLL_MS,10)!=ESP_GSP_CONFIG_SET_OK)
        return MOSAICO_ERROR;
    if(platform_image_close(p)!=MOSAICO_OK)return MOSAICO_BUSY;
    if(app_orientation_set_ui(p->orientation,NULL,false)!=ESP_OK)return MOSAICO_BUSY;
    if(p->prepare_hub(p->ui_owner)!=ESP_GSP_OK)return MOSAICO_BUSY;
    if(esp_gsp_flush(s->hub,UI_FENCE_MS)!=ESP_GSP_OK)return MOSAICO_BUSY;
    esp_err_t error=esp_gsp_esp_lcd_suspend(s->hub,&s->session);
    if(error!=ESP_OK)return platform_error(p,"suspend desktop",error);
    error=esp_gsp_esp_lcd_start_on_session_prepared(s->session,&s->config,prepare,s,&s->app);
    if(error!=ESP_OK) {
        /* The public GSP contract resumes the hub and consumes a failed start's session. */
        s->session=NULL;s->app=NULL;
        return platform_error(p,"start App UI",error);
    }
    p->ui=s->app;p->canvas_bind=config->canvas_bind;p->visible_bind=config->visible_bind;
    if(s->prepare_error!=ESP_GSP_OK)return MOSAICO_ERROR;
    if(app_orientation_set_ui(p->orientation,s->app,!strcmp(p->foreground_id,"hourglass"))!=ESP_OK)return MOSAICO_ERROR;
    ESP_LOGI("app_ui","App scene loaded: bytes=%lu",(unsigned long)config->bundle_size);
    return MOSAICO_OK;
}
static int set_text(void *context,uint16_t bind,const char *value)
{
    app_platform_t *p=context;
    if(!p->scene || !p->scene->app || !value || strnlen(value,UI_TEXT_BYTES+1)>UI_TEXT_BYTES)return MOSAICO_ERROR;
    return ui_result(esp_gsp_set_text(p->ui,bind,value));
}
static int set_visible(void *context,uint16_t bind,uint32_t visible)
{
    app_platform_t *p=context;
    if(!p->scene || !p->scene->app || visible>1)return MOSAICO_ERROR;
    int result=ui_result(esp_gsp_set_visible(p->ui,bind,visible!=0));
    if(result==MOSAICO_OK && bind==p->visible_bind)p->canvas_visible=visible!=0;
    return result;
}
static int set_position(void *context,uint32_t component,int32_t x,int32_t y)
{
    app_platform_t *p=context;
    if(!p->scene || !p->scene->app)return MOSAICO_ERROR;
    esp_gsp_err_t result=esp_gsp_component_set_position(p->ui,component,x,y);
#ifndef MOSAICO_UI_HOST_TEST
    if (result!=ESP_GSP_OK && result!=ESP_GSP_ERR_TIMEOUT && !p->last_error)
        return platform_error(p,"move App component",result);
#endif
    return ui_result(result);
}
static int next_event(void *context,uint16_t *action)
{
    app_platform_t *p=context;platform_ui_t *s=p->scene;
    if(!s || !s->app || !action)return MOSAICO_ERROR;
    if(atomic_exchange(&s->overflow,false))return MOSAICO_ERROR;
    return xQueueReceive(s->events,action,0)==pdTRUE ? MOSAICO_OK : MOSAICO_BUSY;
}
#ifndef MOSAICO_UI_HOST_TEST
bool platform_ui_call(app_platform_t *p,const char *name)
{
    platform_ui_t *s=p->scene;
    if(!s || !s->app || !s->bundle)return false;
    uint32_t key=2166136261u;
    for(const unsigned char *c=(const unsigned char *)name;*c;++c)key=(key^*c)*16777619u;
    uint32_t candidate;
    for(uint16_t id=0;id<UINT16_MAX &&
        esp_gsp_deployable_bundle_action_key(s->bundle,0,id,&candidate)==ESP_GSP_OK;++id) {
        if(candidate==key)return xQueueSend(s->events,&id,0)==pdTRUE;
    }
    return false;
}
#endif
int platform_ui_close(void *context)
{
    app_platform_t *p=context;platform_ui_t *s=p->scene;
    if(!s)return MOSAICO_OK;
    if(s->session) {
        if(app_orientation_set_ui(p->orientation,NULL,false)!=ESP_OK)return MOSAICO_BUSY;
        if(platform_image_close(p)!=MOSAICO_OK)return MOSAICO_BUSY;
        if(p->prepare_hub(p->ui_owner)!=ESP_GSP_OK)return MOSAICO_BUSY;
        esp_gsp_handle_t hub=NULL;
        if(esp_gsp_esp_lcd_resume(s->session,s->app,&hub)!=ESP_OK)return MOSAICO_BUSY;
        s->session=NULL;s->app=NULL;p->ui=hub;
        p->canvas_bind=s->hub_canvas;p->visible_bind=s->hub_visible;
    }
    if(app_orientation_set_ui(p->orientation,p->ui,false)!=ESP_OK)return MOSAICO_BUSY;
    if(s->events)vQueueDelete(s->events);
    if(s->bundle)esp_gsp_deployable_bundle_close(s->bundle);
    free(s->bytes);free(s);p->scene=NULL;
    ESP_LOGI("app_ui","App scene released");return MOSAICO_OK;
}
void platform_ui_services(app_platform_t *p)
{
    p->ui_service=(mosaico_ui_v1){.abi=MOSAICO_UI_ABI,.size=sizeof(p->ui_service),.context=p,
        .open=open_ui,.text=set_text,.visible=set_visible,.next_event=next_event,.close=platform_ui_close,
        .position=set_position};
}
