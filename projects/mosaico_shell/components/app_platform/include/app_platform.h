#pragma once
#include "esp_gsp.h"
#include "mosaico_platform_v1.h"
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
void app_platform_action(app_platform_t *,uint32_t action);

struct app_connectivity;
void app_platform_set_connectivity(app_platform_t *,struct app_connectivity *);
