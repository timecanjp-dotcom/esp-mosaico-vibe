#include "app_hourglass.h"
#include "gsp_sim_bridge.h"
#include "hourglass_ui_ids.h"
#include "mosaico_app_v2.h"
#include <stdlib.h>
#include <string.h>

static struct {
    app_hourglass_t app;
    void *timer;
    const char *scenario;
    uint64_t opened_ms, armed_ms, sample_ms, shake_peak_ms;
    uint16_t pending;
} preview;

static int acceleration(void *ctx, mosaico_acceleration *sample)
{
    (void)ctx;
    uint64_t now = gsp_sim_bridge_time_ms();
    preview.sample_ms += 50;
    *sample = (mosaico_acceleration){.sample_ms = preview.sample_ms, .y_g = -1};
    if (preview.scenario && !strcmp(preview.scenario, "flip") && now - preview.opened_ms >= 2800) {
        sample->y_g = 1;
        sample->rotation = 180;
    }
    if (!preview.armed_ms) return MOSAICO_OK;
    uint64_t age = now - preview.armed_ms;
    if (age < 1200) {
        sample->y_g = 0;
        sample->z_g = 1;
    } else if (preview.app.mode == HOURGLASS_RUNNING &&
               preview.scenario && !strcmp(preview.scenario, "shake")) {
        // Schedule the second peak by elapsed time because simulator RPCs can delay polls.
        if (!preview.shake_peak_ms) {
            sample->x_g = 1.6f;
            preview.shake_peak_ms = now;
        } else if (preview.shake_peak_ms != UINT64_MAX && now - preview.shake_peak_ms >= 150) {
            sample->x_g = -1.6f;
            preview.shake_peak_ms = UINT64_MAX;
        }
    }
    return MOSAICO_OK;
}

static int text(void *ctx, uint16_t bind, const char *value)
{
    return esp_gsp_set_text(ctx, bind, value) == ESP_GSP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}

static int visible(void *ctx, uint16_t bind, uint32_t value)
{
    return esp_gsp_set_visible(ctx, bind, value != 0) == ESP_GSP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}

static int position(void *ctx, uint32_t component, int32_t x, int32_t y)
{
    return esp_gsp_component_set_position(ctx, component, x, y) == ESP_GSP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}

static int next_event(void *ctx, uint16_t *action)
{
    (void)ctx;
    if (preview.pending == UINT16_MAX) return MOSAICO_BUSY;
    *action = preview.pending;
    preview.pending = UINT16_MAX;
    if (*action == GSP_HOURGLASS_ACT_ID_ARM && preview.app.preset) {
        preview.armed_ms = gsp_sim_bridge_time_ms();
        preview.shake_peak_ms = 0;
    }
    return MOSAICO_OK;
}

static void event(esp_gsp_handle_t ui, const esp_gsp_event_t *event, void *ctx)
{
    (void)ui;
    (void)ctx;
    if (event->type == ESP_GSP_EVENT_CALL) preview.pending = event->action_id;
}

static void poll(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    (void)ctx;
    (void)app_hourglass_poll(&preview.app, gsp_sim_bridge_time_ms() * 1000);
}

esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    static mosaico_ui_v1 ui_service = {.text = text, .visible = visible, .next_event = next_event, .position = position};
    static const mosaico_platform_v1 platform = {.ui = &ui_service, .acceleration = acceleration};
    ui_service.context = ui;
    preview.scenario = getenv("MOSAICO_HOURGLASS_SIM");
    preview.opened_ms = gsp_sim_bridge_time_ms();
    preview.pending = UINT16_MAX;
    app_hourglass_init(&preview.app, &platform);
    esp_gsp_err_t result = esp_gsp_on_event(ui, event, NULL);
    if (result != ESP_GSP_OK) return result;
    preview.timer = esp_gsp_timer_create(ui, 20, poll, NULL);
    return preview.timer ? ESP_GSP_OK : ESP_GSP_ERR_NO_MEM;
}

void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    if (preview.timer) (void)esp_gsp_timer_delete(ui, preview.timer);
}
