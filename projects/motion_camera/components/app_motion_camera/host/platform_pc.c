#include "app_motion_camera.h"
#include "gsp_sim_bridge.h"
#include "mosaico_app_v2.h"
#include "motion_camera_ui_ids.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EVENTS = 16 };
static struct {
    esp_gsp_handle_t ui;
    void *timer;
    app_motion_camera_t app;
    uint16_t events[EVENTS];
    unsigned head, tail, captures;
    uint64_t armed_at;
    bool missing, full, camera_open, armed, exited;
} preview;

static int sensor(void *context, uint32_t *value)
{
    (void)context;
    if (preview.missing) {
        *value = MOSAICO_MOTION_MISSING;
    } else {
        uint64_t age = gsp_sim_bridge_time_ms() - preview.armed_at;
        *value = preview.armed && age >= 1000 && age < 1600 ?
                 MOSAICO_MOTION_DETECTED : MOSAICO_MOTION_CLEAR;
    }
    return MOSAICO_OK;
}

static int blank(void *context, uint32_t enabled)
{
    (void)context;
    preview.armed = enabled != 0;
    if (preview.armed) {
        preview.armed_at = gsp_sim_bridge_time_ms();
        fprintf(stderr, "motion_preview: armed\n");
    }
    return MOSAICO_OK;
}

static int capture(void *context)
{
    (void)context;
    if (!preview.armed || !preview.camera_open) return MOSAICO_ERROR;
    fprintf(stderr, "motion_preview: captured %u\n", ++preview.captures);
    return MOSAICO_OK;
}

static int open_camera(void *context)
{
    (void)context;
    preview.camera_open = true;
    return MOSAICO_OK;
}

static int close_camera(void *context)
{
    (void)context;
    preview.camera_open = false;
    return MOSAICO_OK;
}

static int home(void *context)
{
    (void)context;
    preview.exited = true;
    preview.camera_open = preview.armed = false;
    fprintf(stderr, "motion_preview: returned home\n");
    return MOSAICO_OK;
}

static uint32_t available(void *context)
{
    (void)context;
    return preview.full ? 128 * 1024 : 4 * 1024 * 1024;
}

static int set_text(void *context, uint16_t bind, const char *text)
{
    (void)context;
    return esp_gsp_set_text(preview.ui, bind, text) == ESP_GSP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}

static int visible(void *context, uint16_t bind, uint32_t enabled)
{
    (void)context;
    return esp_gsp_set_visible(preview.ui, bind, enabled != 0) == ESP_GSP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}

static int next_event(void *context, uint16_t *action)
{
    (void)context;
    if (preview.head == preview.tail) return MOSAICO_BUSY;
    *action = preview.events[preview.head];
    preview.head = (preview.head + 1) % EVENTS;
    return MOSAICO_OK;
}

static void event(esp_gsp_handle_t ui, const esp_gsp_event_t *event, void *context)
{
    (void)ui;
    (void)context;
    if (event->type != ESP_GSP_EVENT_CALL) return;
    if (event->action_id == GSP_MOTION_ACT_ID_RETURN_HOME) {
        home(NULL);
        return;
    }
    unsigned next = (preview.tail + 1) % EVENTS;
    if (next == preview.head) return;
    preview.events[preview.tail] = event->action_id;
    preview.tail = next;
}

static void poll(esp_gsp_handle_t ui, void *context)
{
    (void)ui;
    (void)context;
    if (preview.exited) {
        preview.exited = false;
        preview.head = preview.tail;
        app_motion_camera_init(&preview.app, preview.app.media, preview.app.motion, preview.app.ui);
    }
    (void)app_motion_camera_poll(&preview.app, gsp_sim_bridge_time_ms() * 1000);
}

esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    static const mosaico_motion_camera_v1 motion = {
        .sensor = sensor, .blank = blank, .capture = capture, .home = home,
    };
    static const mosaico_media_v1 media = {
        .open_camera = open_camera, .close = close_camera, .free_bytes = available,
    };
    static const mosaico_ui_v1 service = {
        .text = set_text, .visible = visible, .next_event = next_event,
    };
    preview.ui = ui;
    const char *mode = getenv("MOSAICO_MOTION_SIM_CASE");
    preview.missing = mode && strcmp(mode, "missing") == 0;
    preview.full = mode && strcmp(mode, "full") == 0;
    app_motion_camera_init(&preview.app, &media, &motion, &service);
    esp_gsp_err_t result = esp_gsp_on_event(ui, event, NULL);
    if (result != ESP_GSP_OK) return result;
    preview.timer = esp_gsp_timer_create(ui, 20, poll, NULL);
    return preview.timer ? ESP_GSP_OK : ESP_GSP_ERR_NO_MEM;
}

void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    if (preview.timer) (void)esp_gsp_timer_delete(ui, preview.timer);
}
