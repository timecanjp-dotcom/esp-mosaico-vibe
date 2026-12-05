#include "platform_internal.h"
#include "app_display.h"
#include "bsp/esp_mosaico.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "mosaico_interact_keys.h"
#include <string.h>

bool platform_motion_camera_selected(const app_platform_t *p)
{
    return strcmp(p->foreground_id, "motion_camera") == 0;
}

int platform_motion_camera_release(app_platform_t *p)
{
    if (p->motion_gpio_ready) {
        if (gpio_reset_pin(p->motion_gpio) != ESP_OK) return MOSAICO_BUSY;
        p->motion_gpio_ready = false;
    }
    if (!p->motion_lease.id) return MOSAICO_OK;
    if (mosaico_module_mgr_release(&p->motion_lease) != ESP_OK) return MOSAICO_BUSY;
    p->motion_lease.id = 0;
    return MOSAICO_OK;
}

static int sensor(void *context, uint32_t *level)
{
    app_platform_t *p = context;
    if (!level || p->closing || !platform_motion_camera_selected(p)) return MOSAICO_ERROR;
    *level = MOSAICO_MOTION_MISSING;

    unsigned slot = p->motion_gpio_ready ? p->motion_module.slot : p->motion_lease.slot;
    if (!p->motion_lease.id && !p->motion_gpio_ready) {
        if (mosaico_module_mgr_init(NULL) != ESP_OK) return MOSAICO_ERROR;
        /* Ordinary leases keep EEPROM probing active for removal detection.
         * The resident shutter keys may already own the slot. They use
         * separate pins, so the foreground can borrow their discovered slot. */
        const mosaico_module_mgr_claim_config_t claim = {
            .slot = MOSAICO_MODULE_MGR_SLOT_AUTO,
            .expected_type = MOSAICO_BOARD_TYPE_INTERACT,
        };
        esp_err_t result = mosaico_module_mgr_claim(&claim, &p->motion_lease);
        if (result == ESP_OK) {
            slot = p->motion_lease.slot;
        } else if (result != ESP_ERR_NOT_FOUND) {
            return MOSAICO_ERROR;
        } else if (mosaico_interact_keys_slot(&slot) != ESP_OK) {
            return MOSAICO_OK;
        }
    }

    mosaico_module_mgr_info_t *info = &p->motion_module;
    if (mosaico_module_mgr_get_info(slot, info) != ESP_OK) return MOSAICO_ERROR;
    if (info->presence != MOSAICO_MODULE_PRESENCE_PRESENT ||
        info->descriptor_state != MOSAICO_MODULE_DESCRIPTOR_VALID ||
        info->eeprom.board_type != MOSAICO_BOARD_TYPE_INTERACT) {
        (void)platform_motion_camera_release(p);
        return MOSAICO_OK;
    }
    gpio_num_t pin = bsp_subboard_map_gpio((bsp_subboard_slot_t)slot, GPIO_NUM_4);
    if (!GPIO_IS_VALID_GPIO(pin)) return MOSAICO_ERROR;
    if (p->motion_gpio_ready && p->motion_gpio != pin) {
        if (gpio_reset_pin(p->motion_gpio) != ESP_OK) return MOSAICO_ERROR;
        p->motion_gpio_ready = false;
    }
    if (!p->motion_gpio_ready) {
        const gpio_config_t config = {
            .pin_bit_mask = BIT64(pin),
            .mode = GPIO_MODE_INPUT,
            .pull_down_en = GPIO_PULLDOWN_ENABLE,
        };
        if (gpio_config(&config) != ESP_OK) return MOSAICO_ERROR;
        p->motion_gpio = pin;
        p->motion_gpio_ready = true;
        p->motion_gpio_high = gpio_get_level(pin) != 0;
        ESP_LOGI("motion_camera","PIR slot=%u gpio=%d initial=%d",slot,(int)pin,p->motion_gpio_high);
    }
    bool high = gpio_get_level(p->motion_gpio) != 0;
    if (high != p->motion_gpio_high && p->motion_screen_blank)
        ESP_LOGI("motion_camera","PIR level=%d",high);
    p->motion_gpio_high = high;
    *level = high ? MOSAICO_MOTION_DETECTED : MOSAICO_MOTION_CLEAR;
    return MOSAICO_OK;
}

int platform_motion_camera_wake(app_platform_t *p)
{
    if (!p->motion_screen_blank) return MOSAICO_OK;
    if (app_display_blank_set(APP_DISPLAY_BLANK_MOTION_CAMERA,false) != ESP_OK) return MOSAICO_BUSY;
    p->motion_screen_blank = false;
    ESP_LOGI("motion_camera","Display restored");
    return MOSAICO_OK;
}

static int blank(void *context, uint32_t enabled)
{
    app_platform_t *p = context;
    if (p->closing || !platform_motion_camera_selected(p)) return MOSAICO_ERROR;
    if (!enabled) return platform_motion_camera_wake(p);
    if (p->motion_screen_blank) return MOSAICO_OK;

    /* Keep panel refresh and touch running. A black GSP view also covers
     * the screen while a touch tap is being recognized. */
    if (app_display_blank_set(APP_DISPLAY_BLANK_MOTION_CAMERA,true) != ESP_OK) return MOSAICO_ERROR;
    p->motion_screen_blank = true;
    ESP_LOGI("motion_camera","Armed, PIR level=%d",p->motion_gpio_high);
    return MOSAICO_OK;
}

static int home(void *context)
{
    app_platform_t *p = context;
    if (p->closing || !platform_motion_camera_selected(p) || !p->return_home) return MOSAICO_ERROR;
    if (!p->return_home(p->ui_owner)) return MOSAICO_BUSY;
    ESP_LOGI("motion_camera","Double tap requested desktop");
    return MOSAICO_OK;
}

void platform_motion_camera_services(app_platform_t *p)
{
    p->motion_camera_service = (mosaico_motion_camera_v1){
        .abi = MOSAICO_MOTION_CAMERA_ABI,
        .size = sizeof(p->motion_camera_service),
        .context = p,
        .sensor = sensor,
        .blank = blank,
        .capture = platform_motion_camera_capture,
        .home = home,
    };
    p->services.motion_camera = &p->motion_camera_service;
}
