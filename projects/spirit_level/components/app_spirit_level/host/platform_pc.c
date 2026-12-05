#include "app_spirit_level.h"
#include "gsp_sim_bridge.h"
#include "mosaico_app_v2.h"
#include "spirit_level_ui_ids.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
    void *timer;
    app_spirit_level_t app;
    const char *pose;
    uint64_t started_ms;
    uint16_t pending_action;
} preview;

static int acceleration(void *context, mosaico_acceleration *sample)
{
    (void)context;
    uint64_t now = gsp_sim_bridge_time_ms();
    *sample = (mosaico_acceleration){.z_g = 1, .sample_ms = now};
    if (!preview.pose) return MOSAICO_OK;
    if (!strcmp(preview.pose, "missing")) return MOSAICO_ERROR;
    if (!strcmp(preview.pose, "upright-face-tilted")) {
        sample->y_g = -0.984808f;
        sample->z_g = 0.173648f;
    } else if (!strcmp(preview.pose, "upright") || !strcmp(preview.pose, "upright-tilted")) {
        sample->y_g = -1;
        sample->z_g = 0;
        if (!strcmp(preview.pose, "upright-tilted") && now - preview.started_ms >= 800) {
            sample->x_g = -0.139126f;
            sample->y_g = -0.989929f;
            sample->z_g = 0.026177f;
        }
    } else if (!strcmp(preview.pose, "tilted") && now - preview.started_ms >= 800) {
        sample->x_g = 0.173648f;
        sample->y_g = -0.087156f;
        sample->z_g = 0.980942f;
    }
    return MOSAICO_OK;
}

static int text(void *context, uint16_t bind, const char *value)
{
    return esp_gsp_set_text(context, bind, value) == ESP_GSP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}

static int visible(void *context, uint16_t bind, uint32_t value)
{
    return esp_gsp_set_visible(context, bind, value != 0) == ESP_GSP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}

static int alignment_chime(void *context)
{
    (void)context;
    fputs("alignment chime\n", stderr);
    return MOSAICO_OK;
}

static int next_event(void *context, uint16_t *action)
{
    (void)context;
    if (preview.pending_action == UINT16_MAX) return MOSAICO_BUSY;
    *action = preview.pending_action;
    preview.pending_action = UINT16_MAX;
    return MOSAICO_OK;
}

static void event(esp_gsp_handle_t ui, const esp_gsp_event_t *event, void *context)
{
    (void)ui;
    (void)context;
    if (event->type == ESP_GSP_EVENT_CALL) preview.pending_action = event->action_id;
}

static void poll(esp_gsp_handle_t ui, void *context)
{
    (void)context;
    if (preview.pending_action == GSP_LEVEL_ACT_ID_RETURN_HOME) {
        preview.pending_action = UINT16_MAX;
        if (preview.app.sent_indicator != UINT16_MAX) visible(ui, preview.app.sent_indicator, false);
        app_spirit_level_init(&preview.app, preview.app.platform);
    }
    (void)app_spirit_level_poll(&preview.app, gsp_sim_bridge_time_ms() * 1000);
}

esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    static mosaico_ui_v1 service = {
        .text = text, .visible = visible, .next_event = next_event,
    };
    static const mosaico_platform_v1 platform = {.size = sizeof(platform), .ui = &service,
        .acceleration = acceleration, .alignment_chime = alignment_chime};
    service.context = ui;
    preview.pending_action = UINT16_MAX;
    preview.pose = getenv("MOSAICO_LEVEL_SIM_POSE");
    preview.started_ms = gsp_sim_bridge_time_ms();
    app_spirit_level_init(&preview.app, &platform);
    esp_gsp_err_t result = esp_gsp_on_event(ui, event, NULL);
    if (result != ESP_GSP_OK) return result;
    preview.timer = esp_gsp_timer_create(ui, 20, poll, NULL);
    return preview.timer ? ESP_GSP_OK : ESP_GSP_ERR_NO_MEM;
}

void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    if (preview.timer) (void)esp_gsp_timer_delete(ui, preview.timer);
}
