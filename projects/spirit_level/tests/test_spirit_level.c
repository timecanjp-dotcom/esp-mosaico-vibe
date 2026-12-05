#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app_spirit_level.h"
#include "mosaico_app_v2.h"
#include "spirit_level_ui_ids.h"

const unsigned char spirit_level_ui_bundle[64] = {0};
const size_t spirit_level_ui_bundle_size = sizeof(spirit_level_ui_bundle);
int app_main(int argc, char **argv);

static const mosaico_app_v2 *published;
static mosaico_acceleration imu = {.z_g = 1};
static int sensor_result, open_result, close_result, actions = -1;
static unsigned closes, cues;
static uint64_t time_us;
static bool bubble;
static int x, y, horizon_angle;
static uint16_t current = UINT16_MAX;
static char mode[32], horizontal[16], vertical[16], status[48];

static int get_sample(void *ctx, mosaico_acceleration *sample)
{
    (void)ctx;
    *sample = imu;
    return sensor_result;
}

static int cue(void *ctx)
{
    (void)ctx;
    assert(current == GSP_LEVEL_BIND_FLAT_ALIGNED || current == GSP_LEVEL_BIND_HORIZON_ALIGNED);
    ++cues;
    return MOSAICO_OK;
}

static int next_event(void *ctx, uint16_t *action)
{
    (void)ctx;
    if (actions < 0) return MOSAICO_BUSY;
    *action = actions;
    actions = -1;
    return MOSAICO_OK;
}

static int set_text(void *ctx, uint16_t bind, const char *value)
{
    (void)ctx;
    switch (bind) {
    case GSP_LEVEL_BIND_UPRIGHT_X:
    case GSP_LEVEL_BIND_ANGLE_X: strcpy(horizontal, value); break;
    case GSP_LEVEL_BIND_UPRIGHT_Y:
    case GSP_LEVEL_BIND_ANGLE_Y: strcpy(vertical, value); break;
    case GSP_LEVEL_BIND_UPRIGHT_STATUS:
    case GSP_LEVEL_BIND_STATUS: strcpy(status, value); break;
    }
    return MOSAICO_OK;
}

static int set_visible(void *ctx, uint16_t bind, uint32_t visible)
{
    (void)ctx;
    const int width = GSP_LEVEL_BUBBLE_RADIUS_STEPS * 2 + 1;
    static const uint16_t ids[2 * GSP_LEVEL_BUBBLE_RADIUS_STEPS + 1]
                             [2 * GSP_LEVEL_BUBBLE_RADIUS_STEPS + 1] = GSP_LEVEL_BUBBLE_BINDS;
    static const uint16_t frames[] = GSP_LEVEL_HORIZON_BINDS;
    if (bind == GSP_LEVEL_BIND_FLAT || bind == GSP_LEVEL_BIND_UPRIGHT) {
        if (visible) strcpy(mode, bind == GSP_LEVEL_BIND_FLAT ? "水平测量" : "垂直测量");
        return MOSAICO_OK;
    }
    if (bind == GSP_LEVEL_BIND_UPRIGHT_LEVEL_STATUS || bind == GSP_LEVEL_BIND_FLAT_LEVEL_STATUS) {
        if (visible) strcpy(status, bind == GSP_LEVEL_BIND_UPRIGHT_LEVEL_STATUS ? "已垂直" : "已水平");
        return MOSAICO_OK;
    }
    if (!visible) {
        assert(current == bind);
        current = UINT16_MAX;
        bubble = false;
        return MOSAICO_OK;
    }
    assert(current == UINT16_MAX);
    if (bind == GSP_LEVEL_BIND_HORIZON_ALIGNED) {
        current = bind;
        return MOSAICO_OK;
    }
    if (bind == GSP_LEVEL_BIND_FLAT_ALIGNED) {
        current = bind;
        x = 224;
        y = 206;
        bubble = true;
        return MOSAICO_OK;
    }
    for (unsigned i = 0; i < sizeof(frames)/sizeof(frames[0]); ++i) {
        if (frames[i] != bind) continue;
        current = bind;
        horizon_angle = (int)i - GSP_LEVEL_HORIZON_LIMIT;
        return MOSAICO_OK;
    }
    for (int row = 0; row < width; ++row) {
        for (int col = 0; col < width; ++col) {
            if (ids[row][col] != bind) continue;
            current = bind;
            x = 224 + (col - GSP_LEVEL_BUBBLE_RADIUS_STEPS) * GSP_LEVEL_BUBBLE_STEP;
            y = 206 + (row - GSP_LEVEL_BUBBLE_RADIUS_STEPS) * GSP_LEVEL_BUBBLE_STEP;
            assert(hypot(x - 224, y - 206) <= 86);
            bubble = true;
            return MOSAICO_OK;
        }
    }
    assert(!"missing bubble binding");
    return MOSAICO_ERROR;
}

static int open_ui(void *ctx, const mosaico_ui_config_v1 *config)
{
    (void)ctx;
    assert(config->bundle_size == 64 && config->home_action == GSP_LEVEL_ACT_ID_RETURN_HOME);
    bubble = false;
    current = UINT16_MAX;
    return open_result;
}

static int close_all(void *ctx)
{
    (void)ctx;
    ++closes;
    return close_result;
}

static uint64_t now(void *ctx)
{
    (void)ctx;
    return time_us;
}

static int publish(void *ctx, const mosaico_app_v2 *app)
{
    (void)ctx;
    assert(!published && !strcmp(app->app_id, "spirit_level") && app->version == 6);
    published = app;
    return MOSAICO_OK;
}

static void tick(void *context, unsigned samples, bool fresh)
{
    for (unsigned i = 0; i < samples; ++i) {
        time_us += 50000;
        if (fresh) imu.sample_ms = time_us / 1000;
        assert(published->poll(context) == MOSAICO_OK);
    }
}

int main(void)
{
    mosaico_ui_v1 ui = {.abi = MOSAICO_UI_ABI, .size = sizeof(ui),
        .open = open_ui, .text = set_text, .visible = set_visible,
        .next_event = next_event};
    mosaico_platform_v1 platform = {.abi = MOSAICO_PLATFORM_ABI,
        .size = offsetof(mosaico_platform_v1, acceleration), .ui = &ui,
        .close = close_all, .time_us = now, .acceleration = get_sample, .alignment_chime = cue};
    const mosaico_host_v2 host = {.abi = MOSAICO_LIFECYCLE_ABI, .size = sizeof(host),
        .publish = publish, .platform = &platform};
    char *argv[] = {(char *)&host};
    assert(app_main(1, argv) == MOSAICO_ERROR && !published);
    platform.size = sizeof(platform);
    ui.size = offsetof(mosaico_ui_v1, next_event);
    assert(app_main(1, argv) == MOSAICO_ERROR && !published);
    ui.size = sizeof(ui);
    assert(app_main(1, argv) == MOSAICO_OK && published);

    void *context = NULL;
    open_result = MOSAICO_ERROR;
    assert(published->start(&context) == MOSAICO_ERROR && context);
    close_result = MOSAICO_BUSY;
    assert(published->stop(context) == MOSAICO_BUSY);
    close_result = open_result = MOSAICO_OK;
    assert(published->stop(context) == MOSAICO_OK && closes == 2);
    assert(published->start(&context) == MOSAICO_OK);

    tick(context, 9, true);
    assert(!strcmp(status, "已水平") && bubble && current == GSP_LEVEL_BIND_FLAT_ALIGNED);
    assert(cues == 1);
    imu.x_g = 0.01309f;
    tick(context, 20, true);
    assert(current != GSP_LEVEL_BIND_FLAT_ALIGNED && cues == 1);
    imu.x_g = 0;
    tick(context, 20, true);
    assert(current == GSP_LEVEL_BIND_FLAT_ALIGNED && cues == 1);
    imu.x_g = 0.5f;
    imu.z_g = sqrtf(0.75f);
    tick(context, 30, true);
    assert(!strcmp(horizontal, "+30.0°") && !strcmp(vertical, "+0.0°") && x == 304);
    assert(!strcmp(status, "调整角度") && current != GSP_LEVEL_BIND_FLAT_ALIGNED);
    imu.rotation = 90;
    tick(context, 1, true);
    assert(!strcmp(horizontal, "+0.0°") && !strcmp(vertical, "+30.0°") && y == 286);

    actions = GSP_LEVEL_ACT_ID_CALIBRATE;
    tick(context, 8, false);
    assert(!strcmp(status, "请保持静止"));
    tick(context, 8, true);
    assert(!strcmp(status, "已归零") && current == GSP_LEVEL_BIND_FLAT_ALIGNED && cues == 2);

    imu = (mosaico_acceleration){.z_g = 1};
    actions = GSP_LEVEL_ACT_ID_TOGGLE_MODE;
    assert(published->stop(context) == MOSAICO_OK);
    assert(published->start(&context) == MOSAICO_OK);
    tick(context, 9, true);
    assert(!strcmp(mode, "垂直测量") && !strcmp(status, "请将开发板竖起") && current == UINT16_MAX);
    actions = GSP_LEVEL_ACT_ID_CALIBRATE;
    tick(context, 62, true);
    assert(!strcmp(status, "校准未完成"));

    imu.y_g = -1;
    imu.z_g = 0;
    tick(context, 35, true);
    assert(!strcmp(status, "已垂直") && current == GSP_LEVEL_BIND_HORIZON_ALIGNED && cues == 3);
    imu.y_g = -0.984808f;
    imu.z_g = 0.173648f;
    tick(context, 35, true);
    assert(!strcmp(horizontal, "0.0°") && !strcmp(vertical, "+10.0°"));
    assert(!strcmp(status, "调整屏面角度") && current == GSP_LEVEL_BIND_HORIZON_ALIGNED && cues == 3);

    imu.x_g = -0.087156f;
    imu.y_g = -0.98106f;
    imu.z_g = 0.173648f;
    tick(context, 30, true);
    assert(!strcmp(horizontal, "-5.1°") && !strcmp(vertical, "+10.0°") && !bubble && horizon_angle == -5);
    imu.z_g = 0.10f;
    tick(context, 25, true);
    assert(horizon_angle == -5 && !strcmp(vertical, "+5.8°"));
    actions = GSP_LEVEL_ACT_ID_CALIBRATE;
    tick(context, 8, true);
    assert(!strcmp(status, "已归零") && current == GSP_LEVEL_BIND_HORIZON_ALIGNED && cues == 4);
    assert(!strcmp(horizontal, "0.0°") && !strcmp(vertical, "0.0°"));
    actions = GSP_LEVEL_ACT_ID_TOGGLE_MODE;
    tick(context, 1, true);
    assert(!strcmp(mode, "水平测量") && strcmp(vertical, "+0.0°"));

    sensor_result = MOSAICO_BUSY;
    tick(context, 1, false);
    assert(!strcmp(status, "等待传感器") && !strcmp(horizontal, "—") && !bubble);
    sensor_result = MOSAICO_ERROR;
    tick(context, 1, false);
    assert(!strcmp(status, "传感器不可用") && !bubble);
    sensor_result = MOSAICO_OK;
    imu.x_g = NAN;
    tick(context, 1, true);
    assert(!strcmp(status, "请保持静止") && !bubble);

    assert(published->stop(context) == MOSAICO_OK);
    platform.size = offsetof(mosaico_platform_v1, alignment_chime);
    imu = (mosaico_acceleration){.z_g = 1};
    assert(published->start(&context) == MOSAICO_OK);
    tick(context, 9, true);
    assert(current == GSP_LEVEL_BIND_FLAT_ALIGNED && cues == 4);
    assert(published->stop(context) == MOSAICO_OK);
    puts("水平仪通过对正提示音、抗抖、旧宿主兼容和测量流程验证");
}
