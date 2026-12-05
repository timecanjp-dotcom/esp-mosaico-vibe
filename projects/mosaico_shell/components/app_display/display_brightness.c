#include "app_display.h"
#include "bsp/display.h"
#include "nvs.h"

/* Resident panel policy, used only by the desktop owner after LCD startup. */
static unsigned brightness_percent=100;
static unsigned blank_reasons;

unsigned app_display_brightness_get(void) {return brightness_percent;}

bool app_display_blank_get(app_display_blank_reason_t reason)
{
    return (blank_reasons & reason)!=0;
}

esp_err_t app_display_blank_set(app_display_blank_reason_t reason,bool blank)
{
    unsigned next=blank ? blank_reasons | reason : blank_reasons & ~(unsigned)reason;
    if (!!next!=!!blank_reasons) {
        esp_err_t error=bsp_display_brightness_set(next ? 0 : (int)brightness_percent);
        if(error!=ESP_OK)return error;
    }
    blank_reasons=next;
    return ESP_OK;
}

esp_err_t app_display_brightness_restore(void)
{
    nvs_handle_t nvs;
    uint8_t saved=100;
    esp_err_t error=nvs_open("mosaico_ui",NVS_READONLY,&nvs);
    if(error==ESP_OK) {
        error=nvs_get_u8(nvs,"screen_pct",&saved);
        nvs_close(nvs);
    }
    if(error!=ESP_OK && error!=ESP_ERR_NVS_NOT_FOUND)return error;
    if(saved<10 || saved>100)saved=100;
    error=bsp_display_brightness_set(blank_reasons ? 0 : saved);
    if(error==ESP_OK)brightness_percent=saved;
    return error;
}

esp_err_t app_display_brightness_set(unsigned percent)
{
    if(percent<10 || percent>100)return ESP_ERR_INVALID_ARG;
    esp_err_t error=blank_reasons ? ESP_OK : bsp_display_brightness_set((int)percent);
    if(error!=ESP_OK)return error;
    brightness_percent=percent;
    /* A storage failure leaves the actual session brightness visible to UI. */
    nvs_handle_t nvs;
    error=nvs_open("mosaico_ui",NVS_READWRITE,&nvs);
    if(error!=ESP_OK)return error;
    error=nvs_set_u8(nvs,"screen_pct",(uint8_t)percent);
    if(error==ESP_OK)error=nvs_commit(nvs);
    nvs_close(nvs);
    return error;
}
