#include "app_orientation.h"
#include "orientation_filter.h"
#include "bsp/esp_mosaico.h"
#include "esp_gsp_esp_lcd.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include <stdlib.h>
#include <stdatomic.h>

struct app_orientation {
    esp_gsp_handle_t ui;
    esp_gsp_esp_lcd_pause_t *pause;
    orientation_filter_t filter;
    atomic_bool touching;
    bool rotation_locked;
    portMUX_TYPE lock;
    app_orientation_status_t status;
    uint64_t next_sample_ms,retry_ms;
};
static void result(app_orientation_t *s,esp_err_t error)
{
    portENTER_CRITICAL(&s->lock);s->status.error=error;portEXIT_CRITICAL(&s->lock);
}
esp_err_t app_orientation_start(esp_gsp_handle_t ui,app_orientation_t **out)
{
    if (!ui || !out) return ESP_ERR_INVALID_ARG;
    *out=NULL;
    app_orientation_t *s=calloc(1,sizeof(*s));
    if (!s) return ESP_ERR_NO_MEM;
    s->ui=ui;s->lock=(portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    atomic_init(&s->touching,false);
    esp_err_t error=bsp_imu_init();
    if (error==ESP_OK) error=bsp_imu_start(NULL);
    s->status.enabled=error==ESP_OK;s->status.error=error;
    s->status.degrees=(unsigned)bsp_display_get_rotation();
    s->status.target=s->status.degrees;
    *out=s;
    if (error!=ESP_OK) ESP_LOGW("orientation","IMU unavailable: %s; keeping display orientation",esp_err_to_name(error));
    else ESP_LOGI("orientation","Gravity rotation enabled; 50ms samples, 250ms stable direction");
    return ESP_OK;
}
void app_orientation_touch(app_orientation_t *s,bool pressed)
{
    if (s) atomic_store(&s->touching,pressed);
}
void app_orientation_status(app_orientation_t *s,app_orientation_status_t *out)
{
    if (!out) return;
    if (!s) { *out=(app_orientation_status_t){.error=ESP_ERR_INVALID_STATE};return; }
    portENTER_CRITICAL(&s->lock);*out=s->status;portEXIT_CRITICAL(&s->lock);
}
void app_orientation_poll(app_orientation_t *s,uint64_t now)
{
    if (!s || !s->ui || !s->status.enabled || now<s->retry_ms) return;
    /* A failed resume retains its token; retry that exact pause before any
     * more sensor/panel operations. Never drop an outstanding render lease. */
    if (s->pause) {
        esp_gsp_handle_t resumed=NULL;
        esp_err_t error=esp_gsp_esp_lcd_resume_paused(s->pause,&resumed);
        if (error==ESP_OK) s->pause=NULL;
        else s->retry_ms=now+1000;
        result(s,error);return;
    }
    if (now<s->next_sample_ms) return;
    s->next_sample_ms=now+50;
    float x=0,y=0,z=0;
    esp_err_t error=bsp_imu_get_accel(&x,&y,&z);
    if (error!=ESP_OK) {
        s->filter=(orientation_filter_t){0};
        portENTER_CRITICAL(&s->lock);
        s->status.sample_valid=false;s->status.error=error;
        portEXIT_CRITICAL(&s->lock);
        s->retry_ms=now+1000;return;
    }
    portENTER_CRITICAL(&s->lock);
    s->status.x_g=x;s->status.y_g=y;s->status.z_g=z;
    s->status.sample_valid=true;s->status.sample_ms=now;
    portEXIT_CRITICAL(&s->lock);
    result(s,ESP_OK);
    if (s->rotation_locked) return;
    unsigned degrees=0;
    /* Board-level alignment: the deployed four-pose check is uniformly 180
     * degrees from the screen frame when raw BMI axes are used directly.
     * Rotate the in-plane sensor basis here, not the generic BSP classifier.
     * Keep raw samples in diagnostics so mounting and filter remain distinct. */
    if (!orientation_filter_update(&s->filter,-x,-y,z,now,&degrees)) return;
    portENTER_CRITICAL(&s->lock);s->status.target=degrees;portEXIT_CRITICAL(&s->lock);
    if (degrees==s->status.degrees || atomic_load(&s->touching)) return;
    /* Pause fences retire all GSP/TE/SPI work before MADCTL/touch changes.
     * Pixel data, JPEG quality and presenter rotation remain unchanged: panel
     * hardware rotates the shared scene, including the video and return button. */
    error=esp_gsp_esp_lcd_pause(s->ui,500,&s->pause);
    if (error!=ESP_OK) { result(s,error);s->retry_ms=now+1000;return; }
    if (!atomic_load(&s->touching)) {
        error=bsp_display_set_rotation((bsp_display_rotation_t)degrees);
        if (error==ESP_OK) {
            portENTER_CRITICAL(&s->lock);s->status.degrees=degrees;portEXIT_CRITICAL(&s->lock);
            ESP_LOGI("orientation","Display/touch=%u accel[g]=%.2f,%.2f,%.2f",degrees,(double)x,(double)y,(double)z);
        }
    }
    result(s,error);
    esp_gsp_handle_t resumed=NULL;
    esp_err_t resume=esp_gsp_esp_lcd_resume_paused(s->pause,&resumed);
    if (resume==ESP_OK) s->pause=NULL;
    else result(s,resume);
    if (error!=ESP_OK || resume!=ESP_OK) s->retry_ms=now+1000;
}

esp_err_t app_orientation_set_ui(app_orientation_t *s,esp_gsp_handle_t ui,bool lock_rotation)
{
    if (!s) return ESP_ERR_INVALID_ARG;
    if (s->pause) return ESP_ERR_INVALID_STATE;
    if (s->rotation_locked!=lock_rotation) {
        s->rotation_locked=lock_rotation;
        s->filter=(orientation_filter_t){0};
        portENTER_CRITICAL(&s->lock);
        s->status.target=s->status.degrees;
        portEXIT_CRITICAL(&s->lock);
    }
    s->ui=ui;atomic_store(&s->touching,false);return ESP_OK;
}
