#include "mosaico_interact_keys.h"
#include "bsp/subboard.h"
#include "mosaico_module_mgr.h"
#include "button_gpio.h"
#include "iot_button.h"
#include "esp_log.h"
#include <stdatomic.h>

enum { KEY_COUNT=2, DISCOVERY_TIMEOUT_MS=1 };
typedef struct {
    button_handle_t button;
    gpio_num_t gpio;
    uint32_t event;
    atomic_bool armed;
} module_key_t;
/* Resident singleton: owner task mutates lifecycle; button timer uses atomics only. */
static struct {
    module_key_t keys[KEY_COUNT];
    mosaico_module_lease_t lease;
    mosaico_module_mgr_info_t info;
    atomic_uint events;
    atomic_bool enabled;
    bool ready,active,present;
    esp_err_t init_error;
} input;

static void pressed(void *button,void *context)
{
    (void)button;module_key_t *key=context;
    bool armed=atomic_exchange(&key->armed,false);
    if (armed && atomic_load(&input.enabled)) atomic_fetch_or(&input.events,key->event);
}
static void released(void *button,void *context)
{
    (void)button;module_key_t *key=context;atomic_store(&key->armed,true);
}
static void reset_input(void)
{
    atomic_store(&input.enabled,false);
    for(unsigned i=0;i<KEY_COUNT;++i)
        atomic_store(&input.keys[i].armed,gpio_get_level(input.keys[i].gpio)!=0);
    atomic_store(&input.events,0);
    atomic_store(&input.enabled,input.active && input.present);
}
void mosaico_interact_keys_set_active(bool active)
{
    if(input.active==active)return;
    input.active=active;
    if(input.ready)reset_input();
}
esp_err_t mosaico_interact_keys_start(void)
{
    if(input.ready)return ESP_OK;
    if(input.init_error!=ESP_OK)return input.init_error;
    esp_err_t error=mosaico_module_mgr_init(NULL);
    if(error!=ESP_OK)return error;
    const mosaico_module_mgr_claim_config_t claim={.expected_type=MOSAICO_BOARD_TYPE_INTERACT,
        .slot=MOSAICO_MODULE_MGR_SLOT_AUTO,.timeout_ms=DISCOVERY_TIMEOUT_MS};
    error=mosaico_module_mgr_claim(&claim,&input.lease);
    if(error!=ESP_OK)return error;
    for(unsigned i=0;i<KEY_COUNT;++i) {
        module_key_t *key=&input.keys[i];
        key->gpio=bsp_subboard_map_gpio((bsp_subboard_slot_t)input.lease.slot,
                                       i==0 ? GPIO_NUM_13 : GPIO_NUM_12);
        key->event=i==0 ? MOSAICO_INTERACT_KEY_L : MOSAICO_INTERACT_KEY_R;
        const button_config_t common={0};
        const button_gpio_config_t gpio={.gpio_num=key->gpio,.active_level=0};
        error=iot_button_new_gpio_device(&common,&gpio,&key->button);
        if(error==ESP_OK)error=iot_button_register_cb(key->button,BUTTON_PRESS_UP,NULL,released,key);
        if(error==ESP_OK)error=iot_button_register_cb(key->button,BUTTON_PRESS_DOWN,NULL,pressed,key);
        if(error!=ESP_OK) {
            if(!input.keys[0].button && !input.keys[1].button) {
                esp_err_t cleanup=mosaico_module_mgr_release(&input.lease);
                if(cleanup==ESP_OK) {input.lease=(mosaico_module_lease_t){0};return error;}
                error=cleanup;
            }
            /* Keep any registered timer callbacks and their owner alive until reboot. */
            input.init_error=error;atomic_store(&input.enabled,false);
            ESP_LOGW("module_keys","Initialization failed: %d; resources retained",error);
            return error;
        }
    }
    input.ready=true;input.present=true;reset_input();
    ESP_LOGI("module_keys","Interaction keys ready: slot=%d KEY_L=GPIO%d KEY_R=GPIO%d",
             input.lease.slot,input.keys[0].gpio,input.keys[1].gpio);
    return ESP_OK;
}
esp_err_t mosaico_interact_keys_take(uint32_t *events)
{
    if(!events)return ESP_ERR_INVALID_ARG;
    *events=0;
    if(!input.ready)return input.init_error!=ESP_OK ? input.init_error : ESP_ERR_INVALID_STATE;
    esp_err_t error=mosaico_module_mgr_get_info(input.lease.slot,&input.info);
    bool present=error==ESP_OK && input.info.presence==MOSAICO_MODULE_PRESENCE_PRESENT &&
        input.info.descriptor_state==MOSAICO_MODULE_DESCRIPTOR_VALID &&
        input.info.eeprom.board_type==MOSAICO_BOARD_TYPE_INTERACT;
    if(!present || present!=input.present) {
        input.present=present;reset_input();
    }
    if(!present)return error!=ESP_OK ? error : ESP_ERR_NOT_FOUND;
    uint32_t pending=atomic_exchange(&input.events,0);
    if(input.active)*events=pending;
    return ESP_OK;
}

esp_err_t mosaico_interact_keys_slot(unsigned *slot)
{
    if (!slot) return ESP_ERR_INVALID_ARG;
    if (!input.lease.id) return ESP_ERR_NOT_FOUND;
    *slot = (unsigned)input.lease.slot;
    return ESP_OK;
}
