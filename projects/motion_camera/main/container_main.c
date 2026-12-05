#include "app_motion_camera.h"
#include "mosaico_app_v2.h"
#include "mosaico_platform_v1.h"
#include "motion_camera_ui_ids.h"

#ifndef APP_VERSION
#define APP_VERSION 1
#endif

static const mosaico_platform_v1 *platform;
static app_motion_camera_t app;

static int start(void **context)
{
    extern const unsigned char motion_camera_ui_bundle[];
    extern const size_t motion_camera_ui_bundle_size;
    *context = &app;
    const mosaico_ui_config_v1 config = {
        .size = sizeof(config),
        .bundle = motion_camera_ui_bundle,
        .bundle_size = motion_camera_ui_bundle_size,
        .canvas_bind = UINT16_MAX,
        .visible_bind = GSP_MOTION_BIND_SETUP,
        .home_action = GSP_MOTION_ACT_ID_RETURN_HOME,
    };
    const mosaico_ui_v1 *ui = platform->ui;
    int result = ui->open(ui->context, &config);
    if (result != MOSAICO_OK) return result;
    app_motion_camera_init(&app, platform->media, platform->motion_camera, ui);
    return MOSAICO_OK;
}

static int poll(void *context)
{
    return app_motion_camera_poll(context, platform->time_us(platform->context));
}

static int stop(void *context)
{
    (void)context;
    return platform->close(platform->context);
}

static const mosaico_app_v2 descriptor = {
    .abi = MOSAICO_LIFECYCLE_ABI, .size = sizeof(descriptor), .app_id = "motion_camera",
    .version = APP_VERSION, .start = start, .poll = poll, .stop = stop,
};

int app_main(int argc, char **argv)
{
    if (argc != 1 || !argv || !argv[0]) return MOSAICO_ERROR;
    const mosaico_host_v2 *host = (const void *)argv[0];
    if (host->abi != MOSAICO_LIFECYCLE_ABI || host->size < sizeof(*host) || !host->publish) return MOSAICO_ERROR;
    const mosaico_platform_v1 *p = host->platform;
    if (!p || p->abi != MOSAICO_PLATFORM_ABI || p->size < offsetof(mosaico_platform_v1, motion_camera) + sizeof(p->motion_camera) || !p->time_us || !p->close) return MOSAICO_ERROR;
    const mosaico_motion_camera_v1 *motion = p->motion_camera;
    const mosaico_media_v1 *media = p->media;
    const mosaico_ui_v1 *ui = p->ui;
    if (!motion || motion->abi != MOSAICO_MOTION_CAMERA_ABI || motion->size < sizeof(*motion) ||
        !motion->sensor || !motion->blank || !motion->capture || !motion->home ||
        !media || media->abi != MOSAICO_MEDIA_ABI ||
        media->size < offsetof(mosaico_media_v1, close) + sizeof(media->close) ||
        !media->open_camera || !media->free_bytes || !media->close ||
        !ui || ui->abi != MOSAICO_UI_ABI || ui->size < offsetof(mosaico_ui_v1, next_event) + sizeof(ui->next_event) ||
        !ui->open || !ui->text || !ui->visible || !ui->next_event) return MOSAICO_ERROR;
    platform = p;
    return host->publish(host->context, &descriptor);
}
