#pragma once
#include "esp_gsp.h"
#include "mosaico_platform_v1.h"
typedef enum {
    PHONE_MIRROR=1, PHONE_PHOTO, PHONE_RECORD, PHONE_RECORD_STOP, PHONE_RADIO,
    PHONE_RADIO_STOP, PHONE_MIRROR_STOP,
} app_phone_action_t;
typedef enum { PHONE_PENDING, PHONE_DONE, PHONE_BUSY, PHONE_FAILED } app_phone_result_t;
typedef struct app_platform app_platform_t;
/* Single display/owner task; create once after GSP starts. Platform and service
 * table live until reboot. Hardware callbacks never enter app/ELF code. */
esp_err_t app_platform_create(esp_gsp_handle_t ui,uint16_t canvas_bind,
                             uint16_t visible_bind,app_platform_t **out);
const mosaico_platform_v1 *app_platform_services(app_platform_t *platform);
/* Owner-task diagnostic; captures the first API failure of the current open. */
int app_platform_last_error(app_platform_t *platform);
void app_platform_reset_error(app_platform_t *platform);

/* Set identity only when the runtime is HOME. The platform scopes media I/O. */
esp_err_t app_platform_select(app_platform_t *,const char *app_id);
/* Desktop owner calls these only while the app runtime is HOME. */
int app_platform_home_hotspot_open(app_platform_t *,char *password,size_t capacity);
int app_platform_home_hotspot_close(app_platform_t *);
void app_platform_action(app_platform_t *,uint32_t action);
/* Routes the red key to the mirror app while it owns the screen. */
void app_platform_poll_screen(app_platform_t *,bool mirroring);
bool app_platform_take_boot_click(app_platform_t *);
void app_platform_boot_button_status(app_platform_t *,uint32_t status[3]);
bool app_platform_capture_active(const app_platform_t *);
bool app_platform_phone_action(app_platform_t *,app_phone_action_t);
uint32_t app_platform_photo_count(const app_platform_t *);
bool app_platform_phone_completed(const app_platform_t *,app_phone_action_t,uint32_t);
esp_err_t app_platform_phone_start(app_platform_t *,void *owner,
    bool (*submit)(void *,app_phone_action_t,uint32_t *),
    app_phone_result_t (*result)(void *,uint32_t));

struct app_connectivity;
void app_platform_set_connectivity(app_platform_t *,struct app_connectivity *);

struct app_orientation;
/* Resident owner callbacks, never supplied by an App/ELF. Configure at boot. */
void app_platform_set_ui_owner(app_platform_t *,struct app_orientation *,
    bool (*return_home)(void *),esp_gsp_err_t (*prepare_hub)(void *),void *context);
