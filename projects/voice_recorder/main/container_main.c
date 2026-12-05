#include "app_recorder.h"
#include "mosaico_app_v2.h"
#include "mosaico_platform_v1.h"
#include "recorder_ui_ids.h"

#ifndef APP_VERSION
#define APP_VERSION 1
#endif

static const mosaico_platform_v1 *platform;
static app_recorder_t app;

static int start(void **context)
{
    extern const unsigned char recorder_ui_bundle[];
    extern const size_t recorder_ui_bundle_size;
    *context = &app;
    const mosaico_ui_config_v1 config = {
        .size = sizeof(config),
        .bundle = recorder_ui_bundle,
        .bundle_size = recorder_ui_bundle_size,
        .canvas_bind = UINT16_MAX,
        .visible_bind = GSP_RECORDER_BIND_HOME_PANEL,
        .home_action = GSP_RECORDER_ACT_ID_RETURN_HOME,
    };
    const mosaico_ui_v1 *ui = platform->ui;
    int result = ui->open(ui->context, &config);
    if (result != MOSAICO_OK) {
        return result;
    }
    return app_recorder_start(&app, platform->recorder, ui);
}

static int poll(void *context)
{
    return app_recorder_poll(context);
}

static int stop(void *context)
{
    (void)context;
    return platform->close(platform->context);
}

static const mosaico_app_v2 descriptor = {
    .abi = MOSAICO_LIFECYCLE_ABI, .size = sizeof(descriptor), .app_id = "voice_recorder",
    .version = APP_VERSION, .start = start, .poll = poll, .stop = stop
};

int app_main(int argc, char **argv)
{
    if (argc != 1 || !argv || !argv[0]) {
        return MOSAICO_ERROR;
    }
    const mosaico_host_v2 *host = (const void *)argv[0];
    if (host->abi != MOSAICO_LIFECYCLE_ABI || host->size < sizeof(*host) || !host->publish) {
        return MOSAICO_ERROR;
    }
    const mosaico_platform_v1 *p = host->platform;
    if (!p || p->abi != MOSAICO_PLATFORM_ABI || p->size < offsetof(mosaico_platform_v1, recorder) + sizeof(p->recorder) || !p->close) {
        return MOSAICO_ERROR;
    }
    const mosaico_recorder_v1 *audio = p->recorder;
    const mosaico_ui_v1 *ui = p->ui;
    if (!audio || audio->abi != MOSAICO_RECORDER_ABI || audio->size < offsetof(mosaico_recorder_v1, unshare) + sizeof(audio->unshare)
        || !audio->status || !audio->record || !audio->pause || !audio->stop || !audio->entry
        || !audio->play || !audio->progress || !audio->share || !audio->unshare || !ui || ui->abi != MOSAICO_UI_ABI
        || ui->size < offsetof(mosaico_ui_v1, next_event) + sizeof(ui->next_event) || !ui->open || !ui->visible || !ui->text || !ui->next_event) {
        return MOSAICO_ERROR;
    }
    platform = p;
    return host->publish(host->context,&descriptor);
}
