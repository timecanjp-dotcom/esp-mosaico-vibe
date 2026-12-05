#include "app_motion_camera.h"
#include "mosaico_app_v2.h"
#include "motion_camera_ui_ids.h"

enum { PAGE_READY, PAGE_COUNTDOWN, PAGE_ARMED, PAGE_STOPPING };
enum { CHECKING, READY, MISSING, NO_SPACE, CAMERA_ERROR, STORAGE_ERROR, SENSOR_ERROR, DISPLAY_ERROR };
enum {
    SECOND_US = 1000000, COUNTDOWN_US = 5 * SECOND_US, CAPTURE_INTERVAL_US = 3 * SECOND_US,
    CAPTURE_TIMEOUT_US = SECOND_US, DOUBLE_TAP_US = 350000, STATUS_INTERVAL_US = 250000,
    MIN_PHOTO_SPACE = MOSAICO_PHOTO_JPEG_MAX + MOSAICO_PHOTO_STORAGE_RESERVE
};
static const char *const notices[] = {
    "正在检测感应模块", "感应模块已就绪", "请连接感应模块", "相册空间不足",
    "相机启动失败", "照片保存失败", "感应模块异常", "屏幕控制失败",
};

void app_motion_camera_init(app_motion_camera_t *app, const mosaico_media_v1 *media,
                            const mosaico_motion_camera_v1 *motion, const mosaico_ui_v1 *ui)
{
    /* Independent ELF has no libc imports. */
    volatile unsigned char *bytes = (void *)app;
    for (unsigned i = 0; i < sizeof(*app); ++i) bytes[i] = 0;
    app->media = media;
    app->motion = motion;
    app->ui = ui;
    app->shown_notice = UINT32_MAX;
    app->shown_page = UINT32_MAX;
}

static void capacity(app_motion_camera_t *app, uint32_t bytes)
{
    const uint32_t kib = bytes / 1024u;
    unsigned length = 0;
    bool started = false;
    char text[24];
    for (uint32_t divisor = 1000000; divisor; divisor /= 10) {
        uint32_t digit = kib / divisor % 10;
        if (digit || started || divisor == 1) {
            text[length++] = (char)('0' + digit);
            started = true;
        }
    }
    text[length++] = ' ';
    text[length++] = 'K';
    text[length++] = 'i';
    text[length++] = 'B';
    text[length] = '\0';
    bool changed = false;
    for (unsigned i = 0; i <= length; ++i) changed |= text[i] != app->capacity[i];
    if (changed && app->ui->text(app->ui->context, GSP_MOTION_BIND_CAPACITY, text) == MOSAICO_OK) {
        for (unsigned i = 0; i <= length; ++i) app->capacity[i] = text[i];
    }
}

static unsigned readiness(app_motion_camera_t *app, uint32_t level)
{
    if (level == MOSAICO_MOTION_MISSING) return MISSING;
    return app->media->free_bytes(app->media->context) < MIN_PHOTO_SPACE ? NO_SPACE : READY;
}

static void stop_for_notice(app_motion_camera_t *app, unsigned notice)
{
    app->notice = notice;
    app->page = PAGE_STOPPING;
    app->pending = false;
}

static void advance_capture(app_motion_camera_t *app, uint64_t now, bool high)
{
    if (app->pending) {
        int result = app->motion->capture(app->motion->context);
        if (result == MOSAICO_BUSY && now < app->capture_timeout) return;
        if (result != MOSAICO_OK) {
            unsigned notice = app->media->free_bytes(app->media->context) < MIN_PHOTO_SPACE ?
                              NO_SPACE : STORAGE_ERROR;
            stop_for_notice(app, notice);
        }
        app->pending = false;
        app->high = high;
        app->next_capture = now + CAPTURE_INTERVAL_US;
        return;
    }
    if (high && !app->high && now >= app->next_capture) {
        app->pending = true;
        app->capture_timeout = now + CAPTURE_TIMEOUT_US;
    }
    app->high = high;
}

static int draw(app_motion_camera_t *app)
{
    const mosaico_ui_v1 *ui = app->ui;
    void *ctx = ui->context;
    bool starting = app->page == PAGE_COUNTDOWN;
    bool blank = app->page == PAGE_ARMED;
    if (app->page != app->shown_page) {
        if (ui->visible(ctx, GSP_MOTION_BIND_SETUP, !starting && !blank) != MOSAICO_OK ||
            ui->visible(ctx, GSP_MOTION_BIND_COUNTDOWN_PANEL, starting) != MOSAICO_OK ||
            ui->visible(ctx, GSP_MOTION_BIND_BLANK_COVER, blank) != MOSAICO_OK) return MOSAICO_BUSY;
        app->shown_page = app->page;
        app->shown_notice = UINT32_MAX;
        app->seconds = 0;
    }
    if (app->notice != app->shown_notice && app->page == PAGE_READY) {
        bool ready = app->notice == READY || app->notice == CAMERA_ERROR ||
                     app->notice == STORAGE_ERROR || app->notice == DISPLAY_ERROR;
        if (ui->text(ctx, GSP_MOTION_BIND_STATUS, notices[app->notice]) != MOSAICO_OK ||
            ui->visible(ctx, GSP_MOTION_BIND_START_ENABLED, ready) != MOSAICO_OK ||
            ui->visible(ctx, GSP_MOTION_BIND_START_DISABLED, !ready) != MOSAICO_OK) return MOSAICO_BUSY;
        app->shown_notice = app->notice;
    }
    return MOSAICO_OK;
}

static void process_action(app_motion_camera_t *app, uint64_t now, uint16_t action)
{
    if (action == GSP_MOTION_ACT_ID_TAP && app->page == PAGE_ARMED) {
        app->leaving = app->tapped && now - app->last_tap <= DOUBLE_TAP_US;
        app->last_tap = now;
        app->tapped = true;
    } else if (action == GSP_MOTION_ACT_ID_CANCEL && app->page == PAGE_COUNTDOWN) {
        stop_for_notice(app, READY);
    } else if (action == GSP_MOTION_ACT_ID_START && app->page == PAGE_READY) {
        uint32_t level;
        unsigned ready = app->motion->sensor(app->motion->context, &level) == MOSAICO_OK ?
                         readiness(app, level) : SENSOR_ERROR;
        app->notice = ready;
        if (ready != READY) return;
        if (app->media->open_camera(app->media->context) != MOSAICO_OK) {
            stop_for_notice(app, CAMERA_ERROR);
            return;
        }
        app->page = PAGE_COUNTDOWN;
        app->deadline = now + COUNTDOWN_US;
        app->tapped = false;
    }
}

int app_motion_camera_poll(app_motion_camera_t *app, uint64_t now)
{
    uint16_t action;
    for (unsigned i = 0; i < 16 && !app->leaving; ++i) {
        int result = app->ui->next_event(app->ui->context, &action);
        if (result == MOSAICO_ERROR) return result;
        if (result != MOSAICO_OK) break;
        process_action(app, now, action);
    }
    if (app->leaving) {
        int result = app->motion->home(app->motion->context);
        return result == MOSAICO_ERROR ? result : MOSAICO_OK;
    }
    if (app->page == PAGE_STOPPING) {
        if (app->media->close(app->media->context) != MOSAICO_OK) return MOSAICO_OK;
        app->page = PAGE_READY;
        if (draw(app) != MOSAICO_OK || app->motion->blank(app->motion->context, 0) != MOSAICO_OK) {
            app->page = PAGE_STOPPING;
        }
        return MOSAICO_OK;
    }

    if (app->page == PAGE_READY && now < app->next_probe) {
        (void)draw(app);
        return MOSAICO_OK;
    }
    uint32_t level;
    int sensed = app->motion->sensor(app->motion->context, &level);
    if (app->page == PAGE_READY) {
        unsigned notice = sensed == MOSAICO_OK ? readiness(app, level) : SENSOR_ERROR;
        if (notice != READY || app->notice <= NO_SPACE || app->notice == SENSOR_ERROR) app->notice = notice;
        capacity(app, app->media->free_bytes(app->media->context));
        app->next_probe = now + STATUS_INTERVAL_US;
    } else if (sensed != MOSAICO_OK || level == MOSAICO_MOTION_MISSING) {
        stop_for_notice(app, sensed == MOSAICO_OK ? MISSING : SENSOR_ERROR);
        return MOSAICO_OK;
    } else if (app->page == PAGE_COUNTDOWN && now >= app->deadline) {
        if (app->motion->blank(app->motion->context, 1) != MOSAICO_OK) {
            stop_for_notice(app, DISPLAY_ERROR);
            return MOSAICO_OK;
        }
        app->page = PAGE_ARMED;
        app->high = level == MOSAICO_MOTION_DETECTED;
        app->next_capture = now;
    } else if (app->page == PAGE_ARMED && app->shown_page == PAGE_ARMED) {
        advance_capture(app, now, level == MOSAICO_MOTION_DETECTED);
    }

    if (draw(app) == MOSAICO_OK && app->page == PAGE_COUNTDOWN) {
        unsigned seconds = (unsigned)(app->deadline - now + SECOND_US - 1) / SECOND_US;
        const char value[2] = {(char)('0' + seconds), '\0'};
        if (seconds != app->seconds &&
            app->ui->text(app->ui->context, GSP_MOTION_BIND_SECONDS, value) == MOSAICO_OK) app->seconds = seconds;
    }
    return MOSAICO_OK;
}
