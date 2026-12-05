#include "platform_internal.h"
#include "mosaico_app_v2.h"
#include "mosaico_acceleration.h"
#include "app_shutter.h"
#include "app_display.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "bsp/esp_mosaico.h"
#include "driver/gpio.h"
#include <stdlib.h>
#include <string.h>

enum { PLATFORM_INPUT_BOOT_CLICK=1u<<8 };

static void clicked(void *button,void *context)
{
    (void)button;app_platform_t *p=context;
    atomic_store(&p->screen_toggle,true);
}
static void double_clicked(void *button,void *context)
{
    (void)button;app_platform_t *p=context;
    atomic_fetch_or(&p->input,MOSAICO_INPUT_DOUBLE_CLICK);
}
static void boot_clicked(void *button,void *context)
{
    (void)button;app_platform_t *p=context;
    atomic_fetch_add(&p->boot_clicks,1);
    atomic_fetch_or(&p->input,PLATFORM_INPUT_BOOT_CLICK);
    atomic_fetch_or(&p->app_actions,MOSAICO_ACTION_FILTER);
}
static void boot_pressed(void *button,void *context)
{
    (void)button;app_platform_t *p=context;
    atomic_fetch_add(&p->boot_presses,1);
}
static uint32_t input_events(void *context)
{
    app_platform_t *p=context;
    uint32_t events=atomic_exchange(&p->input,0);
    if (!strcmp(p->foreground_id,"mirror")) {
        // Installed mirror apps read the legacy double-click bit as their shutter command.
        events&=~(uint32_t)MOSAICO_INPUT_DOUBLE_CLICK;
        if (events&PLATFORM_INPUT_BOOT_CLICK) events|=MOSAICO_INPUT_DOUBLE_CLICK;
    }
    return events&~(uint32_t)PLATFORM_INPUT_BOOT_CLICK;
}
bool app_platform_take_boot_click(app_platform_t *p)
{
    return (atomic_fetch_and(&p->input,~(uint32_t)PLATFORM_INPUT_BOOT_CLICK)&PLATFORM_INPUT_BOOT_CLICK)!=0;
}
void app_platform_boot_button_status(app_platform_t *p,uint32_t status[3])
{
    status[0]=gpio_get_level(BSP_BUTTON_BOOT_GPIO)==BSP_BUTTON_ACTIVE_LEVEL;
    status[1]=atomic_load(&p->boot_presses);
    status[2]=atomic_load(&p->boot_clicks);
}
static int consumer_key(void *context,uint16_t usage)
{
    (void)context;
    return usage==0xe9 && app_shutter_trigger()==ESP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}

void app_platform_poll_screen(app_platform_t *p,bool mirroring)
{
    if (!atomic_exchange(&p->screen_toggle,false)) return;
    if (mirroring) {
        atomic_fetch_or(&p->input,MOSAICO_INPUT_CLICK);
        return;
    }
    bool sensing=p->motion_screen_blank;
    bool blank=!sensing && !app_display_blank_get(APP_DISPLAY_BLANK_BUTTON);
    esp_err_t error=app_display_blank_set(APP_DISPLAY_BLANK_BUTTON,blank);
    if (error!=ESP_OK) {
        ESP_LOGW("platform","Screen button failed: %s",esp_err_to_name(error));
        return;
    }
    if (sensing && !p->return_home(p->ui_owner)) {
        atomic_store(&p->screen_toggle,true);
        return;
    }
    ESP_LOGI("platform","Screen button: %s",sensing ? "exit sensing" : blank ? "blank" : "wake");
}
static uint64_t time_us(void *context) { (void)context;return (uint64_t)esp_timer_get_time(); }
static int acceleration(void *context,mosaico_acceleration *out)
{
    app_platform_t *p=context;
    if (!out || p->closing) return MOSAICO_ERROR;
    app_orientation_status_t status;
    app_orientation_status(p->orientation,&status);
    if (!status.enabled || (!status.sample_valid && status.error!=ESP_OK)) return MOSAICO_ERROR;
    if (!status.sample_valid || time_us(p)/1000-status.sample_ms>250) return MOSAICO_BUSY;
    *out=(mosaico_acceleration){.x_g=-status.x_g,.y_g=-status.y_g,.z_g=status.z_g,
        .rotation=status.degrees,.sample_ms=status.sample_ms};
    return MOSAICO_OK;
}
static int alignment_chime(void *context)
{
    app_platform_t *p=context;
    if (p->closing || !p->scene || strcmp(p->foreground_id,"spirit_level"))
        return MOSAICO_ERROR;
    if (alignment_sound_play(&p->alignment_sound)==ESP_OK) return MOSAICO_OK;
    ESP_LOGW("level_sound","Alignment cue unavailable");
    return MOSAICO_ERROR;
}
static int close_services(void *context)
{
    app_platform_t *p=context;p->closing=true;
    if (camera_sound_close(&p->alignment_sound)!=ESP_OK) return MOSAICO_BUSY;
    int result=platform_motion_camera_release(p);
    if (result!=MOSAICO_OK) return result;
    result=platform_recorder_close(p);
    if (result!=MOSAICO_OK) return result;
    result=platform_radio_close(p);
    if (result!=MOSAICO_OK) return result;
    result=platform_audio_close(p);
    if (result!=MOSAICO_OK) return result;
    result=platform_photo_review_close(p);
    if (result!=MOSAICO_OK) return result;
    result=platform_photo_share_close(p);
    if (result!=MOSAICO_OK) return result;
    result=platform_camera_close(p);
    if (result!=MOSAICO_OK) return result;
    result=platform_network_close(p);
    if (result!=MOSAICO_OK) return result;
    result=app_connectivity_client_close(p->connectivity);
    if (result!=MOSAICO_OK) return result;
    result=platform_image_close(p);
    if (result!=MOSAICO_OK) return result;
    result=platform_ui_close(p);
    if (result!=MOSAICO_OK) return result;
    result=platform_motion_camera_wake(p);
    if (result!=MOSAICO_OK) return result;
    if (!strcmp(p->foreground_id,"mirror")) atomic_store(&p->screen_toggle,false);
    p->closing=false;atomic_store(&p->input,0);
    return MOSAICO_OK;
}
esp_err_t app_platform_create(esp_gsp_handle_t ui,uint16_t canvas,uint16_t visible,app_platform_t **out)
{
    if (!ui || !out) return ESP_ERR_INVALID_ARG;
    *out=NULL;
    app_platform_t *p=calloc(1,sizeof(*p));
    if (!p) return ESP_ERR_NO_MEM;
    p->ui=ui;p->canvas_bind=canvas;p->visible_bind=visible;
    p->info_lock=(portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    atomic_init(&p->input,0);
    atomic_init(&p->boot_presses,0);
    atomic_init(&p->boot_clicks,0);
    atomic_init(&p->screen_toggle,false);
    atomic_init(&p->app_actions,0);
    for (unsigned i=0;i<2;++i) atomic_init(&p->rgb[i].borrowed,false);
    /* Generic board inputs/HID stay host-owned until reboot; no callback can
     * reference ELF code. HID pairing is a container-level persistent service. */
    int count=0;
    esp_err_t result=bsp_iot_button_create(p->buttons,&count,BSP_BUTTON_NUM);
    if (result==ESP_OK) {
        const button_config_t common={0};
        const button_gpio_config_t gpio={.gpio_num=BSP_BUTTON_BOOT_GPIO,
            .active_level=BSP_BUTTON_ACTIVE_LEVEL,.enable_power_save=false,.disable_pull=false};
        result=iot_button_new_gpio_device(&common,&gpio,&p->buttons[PLATFORM_FILTER_BUTTON]);
        if (result==ESP_OK)++count;
    }
    if (result==ESP_OK)
        result=iot_button_register_cb(p->buttons[BSP_BUTTON_AI],BUTTON_SINGLE_CLICK,NULL,clicked,p);
    if (result==ESP_OK)
        result=iot_button_register_cb(p->buttons[BSP_BUTTON_AI],BUTTON_DOUBLE_CLICK,NULL,double_clicked,p);
    if (result==ESP_OK)
        result=iot_button_register_cb(p->buttons[PLATFORM_FILTER_BUTTON],BUTTON_SINGLE_CLICK,NULL,boot_clicked,p);
    if (result==ESP_OK)
        result=iot_button_register_cb(p->buttons[PLATFORM_FILTER_BUTTON],BUTTON_PRESS_DOWN,NULL,boot_pressed,p);
    if (result!=ESP_OK) {
        /* A failed deletion cannot permit freeing callback-owned context. */
        bool retained=false;
        for (int i=0;i<count;++i)
            if (p->buttons[i] && iot_button_delete(p->buttons[i])!=ESP_OK) retained=true;
        if (!retained) free(p);
        return result;
    }
    p->services=(mosaico_platform_v1){.abi=1,.size=sizeof(p->services),.context=p,
        .open_ap=platform_open_ap,.open_http=platform_open_http,.set_info=platform_set_info,
        .take_upload=platform_take_upload,.release_upload=platform_release_upload,
        .present_jpeg=platform_present_jpeg,.input_events=input_events,
        .consumer_key=consumer_key,.time_us=time_us,.close=close_services,.acceleration=acceleration,
        .alignment_chime=alignment_chime};
    platform_camera_services(p);
    p->services.media=&p->media;
    platform_ui_services(p);p->services.ui=&p->ui_service;
    platform_audio_services(p);p->services.audio=&p->audio_service;
    platform_recorder_services(p);p->services.recorder=&p->recorder_service;
    platform_radio_services(p);p->services.radio=&p->radio_service;
    platform_motion_camera_services(p);
    *out=p;return ESP_OK;
}
const mosaico_platform_v1 *app_platform_services(app_platform_t *p) { return &p->services; }
int app_platform_last_error(app_platform_t *p) { return p ? p->last_error : 0; }
void app_platform_reset_error(app_platform_t *p) { if(p)p->last_error=0; }
int platform_error(app_platform_t *p,const char *stage,esp_err_t error)
{
    if (!p->last_error) p->last_error=error;
    ESP_LOGE("platform","%s failed: %s (0x%x)",stage,esp_err_to_name(error),(unsigned)error);
    return MOSAICO_ERROR;
}

esp_err_t app_platform_select(app_platform_t *p,const char *id)
{
    if (!p || p->camera || p->audio || p->radio || p->recorder || p->photo_share || p->photo_review || p->scene || p->motion_lease.id || p->motion_screen_blank || !id || id[0]<'a' || id[0]>'z' || strlen(id)>48) return ESP_ERR_INVALID_ARG;
    for (const char *s=id;*s;++s)
        if (!(*s>='a' && *s<='z') && !(*s>='0' && *s<='9') && *s!='_') return ESP_ERR_INVALID_ARG;
    strcpy(p->foreground_id,id);atomic_store(&p->input,0);atomic_store(&p->app_actions,0);
    return ESP_OK;
}
void app_platform_action(app_platform_t *p,uint32_t action)
{
    if (p) atomic_fetch_or(&p->app_actions,action);
}

bool app_platform_phone_action(app_platform_t *p,app_phone_action_t action)
{
    switch(action) {
    case PHONE_MIRROR: return true;
    case PHONE_PHOTO:
        if(!p->camera || p->photo_review || p->photo_share)return false;
        app_platform_action(p,MOSAICO_ACTION_SHUTTER);return true;
    case PHONE_RECORD:
        if(app_platform_capture_active(p))return true;
        (void)platform_ui_call(p,"return_to_home");
        return platform_ui_call(p,"start_recording");
    case PHONE_RECORD_STOP:
        return !app_platform_capture_active(p) || platform_ui_call(p,"stop");
    case PHONE_RADIO:
        return p->audio || platform_ui_call(p,"toggle");
    case PHONE_RADIO_STOP:
        return !p->audio || platform_ui_call(p,"toggle");
    default: return false;
    }
}

uint32_t app_platform_photo_count(const app_platform_t *p) { return p->photo_saved; }

bool app_platform_phone_completed(const app_platform_t *p,app_phone_action_t action,uint32_t photo_count)
{
    switch(action) {
    case PHONE_PHOTO: return p->photo_saved!=photo_count;
    case PHONE_RECORD: return app_platform_capture_active(p);
    case PHONE_RECORD_STOP: return !app_platform_capture_active(p);
    case PHONE_RADIO: return p->audio!=NULL;
    case PHONE_RADIO_STOP: return p->audio==NULL;
    default: return true;
    }
}

void app_platform_set_connectivity(app_platform_t *p,app_connectivity_t *connectivity)
{ if(p)p->connectivity=connectivity; }

void app_platform_set_ui_owner(app_platform_t *p,struct app_orientation *orientation,
    bool (*return_home)(void *),esp_gsp_err_t (*prepare_hub)(void *),void *context)
{
    p->orientation=orientation;p->return_home=return_home;p->prepare_hub=prepare_hub;p->ui_owner=context;
}
