#include "app_spirit_level.h"
#include "mosaico_app_v2.h"
#include "spirit_level_ui_ids.h"

enum {
    SAMPLE_US = 50000, STABLE_SAMPLES = 6, CALIBRATE_US = 3000000, NOTICE_US = 1500000,
    NO_ANGLE = 10000, BUBBLE_LIMIT = 78, BUBBLE_WIDTH = GSP_LEVEL_BUBBLE_RADIUS_STEPS * 2 + 1,
};

static float absolute(float x)
{
    return x < 0 ? -x : x;
}

static float length(float x, float y)
{
    return __builtin_sqrtf(x * x + y * y);
}

static float angle(float y, float x)
{
    if (y == 0) return 0;
    float a = absolute(y);
    bool steep = a > x;
    float t = steep ? x / a : a / x;
    float quarter = 0;
    // Range reduction keeps the atan series argument within ±tan(π/8).
    if (t > 0.41421356f) {
        t = (t - 1) / (t + 1);
        quarter = 45;
    }
    float t2 = t * t;
    float degrees = quarter + 57.2957795f * t *
        (1 - t2 * (1.0f/3 - t2 * (1.0f/5 - t2 * (1.0f/7 - t2 / 9))));
    if (steep) degrees = 90 - degrees;
    return y < 0 ? -degrees : degrees;
}

static level_angles_t angles(const app_spirit_level_t *app)
{
    float x = app->gravity[0], y = app->gravity[1], z = app->gravity[2];
    if (!app->vertical) return (level_angles_t){angle(x, length(y, z)), angle(y, length(x, z))};
    // Measure the closest board edge, independent of screen auto-rotation.
    float edge = absolute(x) > absolute(y) ? angle(x > 0 ? y : -y, absolute(x))
                                          : angle(y > 0 ? -x : x, absolute(y));
    return (level_angles_t){edge, angle(z, length(x, y))};
}

static level_angles_t relative(const app_spirit_level_t *app, level_angles_t raw)
{
    float x = raw.x - app->zero[app->vertical].x;
    float y = raw.y - app->zero[app->vertical].y;
    if (!app->vertical) {
        switch (app->rotation) {
        case 90: return (level_angles_t){-y, x};
        case 180: return (level_angles_t){-x, -y};
        case 270: return (level_angles_t){y, -x};
        default: break;
        }
    }
    return (level_angles_t){x, y};
}

static bool update_sample(app_spirit_level_t *app, const mosaico_acceleration *sample)
{
    const float value[] = {sample->x_g, sample->y_g, sample->z_g};
    float magnitude = value[0]*value[0] + value[1]*value[1] + value[2]*value[2];
    if (!(magnitude >= 0.81f && magnitude <= 1.21f)) return false;
    app->rotation = sample->rotation;
    if (app->sampled && sample->sample_ms == app->sample_ms) return true;
    bool continuous = app->sampled && sample->sample_ms - app->sample_ms <= 150;
    bool steady = continuous;
    for (unsigned i = 0; i < 3; ++i) {
        if (absolute(value[i] - app->last[i]) > 0.010f) steady = false;
        app->last[i] = value[i];
        app->gravity[i] = continuous ? app->gravity[i] + 0.35f * (value[i] - app->gravity[i]) : value[i];
        if (absolute(value[i] - app->gravity[i]) > 0.004f) steady = false;
    }
    if (!steady) app->stable_samples = 0;
    else if (app->stable_samples < STABLE_SAMPLES) ++app->stable_samples;
    app->sampled = true;
    app->sample_ms = sample->sample_ms;
    return true;
}

static int round_int(float value)
{
    return (int)(value + (value < 0 ? -0.5f : 0.5f));
}

static void show_angle(const mosaico_ui_v1 *ui, uint16_t bind, int value, bool signed_zero, int *sent)
{
    if (value == *sent) return;
    char text[10];
    const char *display = "—";
    if (value != NO_ANGLE) {
        unsigned n = value < 0 ? -value : value;
        unsigned whole = n / 10;
        unsigned i = 0;
        if (value < 0) text[i++] = '-';
        else if (value || signed_zero) text[i++] = '+';
        if (whole >= 100) text[i++] = '0' + whole / 100;
        if (whole >= 10) text[i++] = '0' + whole / 10 % 10;
        text[i++] = '0' + whole % 10;
        text[i++] = '.';
        text[i++] = '0' + n % 10;
        text[i++] = (char)0xc2;
        text[i++] = (char)0xb0;
        text[i] = 0;
        display = text;
    }
    if (ui->text(ui->context, bind, display) == MOSAICO_OK) *sent = value;
}

static uint16_t indicator(bool vertical, level_angles_t measured, bool indicator_aligned)
{
    if (indicator_aligned) return vertical ? GSP_LEVEL_BIND_HORIZON_ALIGNED : GSP_LEVEL_BIND_FLAT_ALIGNED;
    if (vertical) {
        // shortcut: one-degree frames up to ±20° to keep the centered line clear of the readouts.
        static const uint16_t frames[] = GSP_LEVEL_HORIZON_BINDS;
        int degrees = round_int(measured.x);
        if (degrees > GSP_LEVEL_HORIZON_LIMIT) degrees = GSP_LEVEL_HORIZON_LIMIT;
        if (degrees < -GSP_LEVEL_HORIZON_LIMIT) degrees = -GSP_LEVEL_HORIZON_LIMIT;
        return frames[degrees + GSP_LEVEL_HORIZON_LIMIT];
    }

    // shortcut: 10 px steps through visibility binds, until dynamic positions work on-device.
    static const uint16_t bubbles[BUBBLE_WIDTH][BUBBLE_WIDTH] = GSP_LEVEL_BUBBLE_BINDS;
    float x = measured.x * 8, y = measured.y * 8;
    float distance = length(x, y);
    if (distance > BUBBLE_LIMIT) {
        x *= BUBBLE_LIMIT / distance;
        y *= BUBBLE_LIMIT / distance;
    }
    int col = GSP_LEVEL_BUBBLE_RADIUS_STEPS + round_int(x / GSP_LEVEL_BUBBLE_STEP);
    int row = GSP_LEVEL_BUBBLE_RADIUS_STEPS + round_int(y / GSP_LEVEL_BUBBLE_STEP);
    return bubbles[row][col];
}

static void render(app_spirit_level_t *app, bool usable, level_angles_t measured,
                   bool indicator_aligned, const char *status)
{
    const mosaico_ui_v1 *ui = app->platform->ui;
    void *ctx = ui->context;
    bool vertical = app->vertical;
    bool switching = app->sent_mode != (int)vertical;
    if (switching) {
        app->sent_angle_x = app->sent_angle_y = NO_ANGLE + 1;
        app->sent_status = "";
    }

    show_angle(ui, vertical ? GSP_LEVEL_BIND_UPRIGHT_X : GSP_LEVEL_BIND_ANGLE_X,
               usable ? round_int(measured.x * 10) : NO_ANGLE, !vertical, &app->sent_angle_x);
    show_angle(ui, vertical ? GSP_LEVEL_BIND_UPRIGHT_Y : GSP_LEVEL_BIND_ANGLE_Y,
               usable ? round_int(measured.y * 10) : NO_ANGLE, !vertical, &app->sent_angle_y);
    uint16_t status_bind = vertical ? GSP_LEVEL_BIND_UPRIGHT_STATUS : GSP_LEVEL_BIND_STATUS;
    if (status != app->sent_status &&
        ui->text(ctx, status_bind, status ? status : "") == MOSAICO_OK &&
        ui->visible(ctx, vertical ? GSP_LEVEL_BIND_UPRIGHT_LEVEL_STATUS : GSP_LEVEL_BIND_FLAT_LEVEL_STATUS,
                    !status) == MOSAICO_OK)
        app->sent_status = status;

    uint16_t drawn = usable ? indicator(vertical, measured, indicator_aligned) : UINT16_MAX;
    if (drawn != app->sent_indicator) {
        if (app->sent_indicator != UINT16_MAX &&
            ui->visible(ctx, app->sent_indicator, false) != MOSAICO_OK) return;
        app->sent_indicator = UINT16_MAX;
        if (drawn != UINT16_MAX && ui->visible(ctx, drawn, true) != MOSAICO_OK) return;
        app->sent_indicator = drawn;
    }
    if (switching &&
        ui->visible(ctx, vertical ? GSP_LEVEL_BIND_FLAT : GSP_LEVEL_BIND_UPRIGHT, false) == MOSAICO_OK &&
        ui->visible(ctx, vertical ? GSP_LEVEL_BIND_UPRIGHT : GSP_LEVEL_BIND_FLAT, true) == MOSAICO_OK)
        app->sent_mode = vertical;
}

void app_spirit_level_init(app_spirit_level_t *app, const mosaico_platform_v1 *platform)
{
    // This standalone ELF has no libc. Volatile stores prevent a memset import.
    volatile unsigned char *bytes = (volatile unsigned char *)app;
    for (unsigned i = 0; i < sizeof(*app); ++i) bytes[i] = 0;
    app->platform = platform;
    app->sent_mode = -1;
    app->sent_angle_x = app->sent_angle_y = NO_ANGLE + 1;
    app->sent_indicator = UINT16_MAX;
}

int app_spirit_level_poll(app_spirit_level_t *app, uint64_t now_us)
{
    if (now_us < app->next_us) return MOSAICO_OK;
    app->next_us = now_us + SAMPLE_US;
    const mosaico_platform_v1 *p = app->platform;
    const mosaico_ui_v1 *ui = p->ui;
    uint16_t action;
    if (ui->next_event(ui->context, &action) == MOSAICO_OK) {
        if (action == GSP_LEVEL_ACT_ID_TOGGLE_MODE) {
            app->vertical = !app->vertical;
            app->announced = false;
            app->calibrate_until = app->notice_until = 0;
        } else if (action == GSP_LEVEL_ACT_ID_CALIBRATE) {
            app->calibrate_until = now_us + CALIBRATE_US;
            app->notice_until = 0;
            app->stable_samples = 0;
        }
    }

    mosaico_acceleration sample;
    int result = p->acceleration(p->context, &sample);
    bool valid = result == MOSAICO_OK && update_sample(app, &sample);
    if (!valid) {
        app->sampled = false;
        app->stable_samples = 0;
    }
    bool upright = !app->vertical || length(app->gravity[0], app->gravity[1]) >= 0.25f;
    bool usable = valid && upright;
    bool stable = app->stable_samples >= STABLE_SAMPLES;
    level_angles_t raw = usable ? angles(app) : (level_angles_t){0, 0};
    const char *notice = NULL;

    if (app->calibrate_until) {
        if (now_us >= app->calibrate_until) {
            app->calibrated = false;
            app->calibrate_until = 0;
            app->notice_until = now_us + NOTICE_US;
        } else if (usable && stable) {
            app->zero[app->vertical] = raw;
            app->calibrate_until = 0;
            app->notice_until = now_us + NOTICE_US;
            app->calibrated = true;
        }
    }
    level_angles_t measured = relative(app, raw);
    bool side_aligned = absolute(measured.x) <= 0.5f;
    bool aligned = side_aligned && absolute(measured.y) <= 0.5f;
    if (now_us < app->notice_until) notice = app->calibrated ? "已归零" : "校准未完成";
    const char *status = result == MOSAICO_ERROR ? "传感器不可用" :
        result == MOSAICO_BUSY ? "等待传感器" :
        !valid ? "请保持静止" :
        notice ? notice :
        !upright ? "请将开发板竖起" :
        !stable || app->calibrate_until ? "请保持静止" :
        aligned ? NULL :
        app->vertical && side_aligned ? "调整屏面角度" : "调整角度";
    bool indicator_aligned = app->vertical ? side_aligned : aligned;
    render(app, usable, measured, indicator_aligned, status);
    if (usable && (absolute(measured.x) > 1.0f || (!app->vertical && absolute(measured.y) > 1.0f)))
        app->announced = false;
    uint16_t green = app->vertical ? GSP_LEVEL_BIND_HORIZON_ALIGNED : GSP_LEVEL_BIND_FLAT_ALIGNED;
    if (usable && indicator_aligned && !app->announced && app->sent_mode == (int)app->vertical &&
        app->sent_indicator == green && p->size >= offsetof(mosaico_platform_v1, alignment_chime) + sizeof(p->alignment_chime) &&
        p->alignment_chime)
        app->announced = p->alignment_chime(p->context) != MOSAICO_BUSY;
    return MOSAICO_OK;
}
