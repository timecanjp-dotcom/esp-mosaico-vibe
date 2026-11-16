#include "platform_internal.h"
#include "mosaico_app_v2.h"
#include "app_shutter.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <stdlib.h>
#include <string.h>

static void clicked(void *button,void *context)
{
    (void)button;app_platform_t *p=context;
    atomic_fetch_or(&p->input,MOSAICO_INPUT_CLICK);
}
static void double_clicked(void *button,void *context)
{
    (void)button;app_platform_t *p=context;
    atomic_fetch_or(&p->input,MOSAICO_INPUT_DOUBLE_CLICK);
}
static uint32_t input_events(void *context)
{
    app_platform_t *p=context;return atomic_exchange(&p->input,0);
}
static int consumer_key(void *context,uint16_t usage)
{
    (void)context;
    return usage==0xe9 && app_shutter_trigger()==ESP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}
static uint64_t time_us(void *context) { (void)context;return (uint64_t)esp_timer_get_time(); }
static int close_services(void *context)
{
    app_platform_t *p=context;p->closing=true;
    int result=platform_photo_share_close(p);
    if (result!=MOSAICO_OK) return result;
    result=platform_camera_close(p);
    if (result!=MOSAICO_OK) return result;
    result=platform_network_close(p);
    if (result!=MOSAICO_OK) return result;
    result=app_connectivity_client_close(p->connectivity);
    if (result!=MOSAICO_OK) return result;
    result=platform_image_close(p);
    if (result!=MOSAICO_OK) return result;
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
    atomic_init(&p->app_actions,0);
    for (unsigned i=0;i<2;++i) atomic_init(&p->rgb[i].borrowed,false);
    /* Generic board inputs/HID stay host-owned until reboot; no callback can
     * reference ELF code. HID pairing is a container-level persistent service. */
    int count=0;
    esp_err_t result=bsp_iot_button_create(p->buttons,&count,BSP_BUTTON_NUM);
    if (result!=ESP_OK) { free(p);return result; }
    result=iot_button_register_cb(p->buttons[BSP_BUTTON_AI],BUTTON_SINGLE_CLICK,NULL,clicked,p);
    if (result==ESP_OK)
        result=iot_button_register_cb(p->buttons[BSP_BUTTON_AI],BUTTON_DOUBLE_CLICK,NULL,double_clicked,p);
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
        .consumer_key=consumer_key,.time_us=time_us,.close=close_services};
    platform_camera_services(p);
    p->services.media=&p->media;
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
    if (!p || p->camera || p->photo_share || !id || id[0]<'a' || id[0]>'z' || strlen(id)>48) return ESP_ERR_INVALID_ARG;
    for (const char *s=id;*s;++s)
        if (!(*s>='a' && *s<='z') && !(*s>='0' && *s<='9') && *s!='_') return ESP_ERR_INVALID_ARG;
    strcpy(p->foreground_id,id);atomic_store(&p->input,0);atomic_store(&p->app_actions,0);
    return ESP_OK;
}
void app_platform_action(app_platform_t *p,uint32_t action)
{
    if (p) atomic_fetch_or(&p->app_actions,action);
}

void app_platform_set_connectivity(app_platform_t *p,app_connectivity_t *connectivity)
{ if(p)p->connectivity=connectivity; }
