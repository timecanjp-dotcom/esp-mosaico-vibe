#include "app_spirit_level.h"
#include "mosaico_app_v2.h"
#include "spirit_level_ui_ids.h"

#ifndef APP_VERSION
#define APP_VERSION 6
#endif

static const mosaico_platform_v1 *platform;
static app_spirit_level_t app;

static int start(void **context)
{
    extern const unsigned char spirit_level_ui_bundle[];
    extern const size_t spirit_level_ui_bundle_size;
    *context = &app;
    const mosaico_ui_config_v1 config = {
        .size = sizeof(config),
        .bundle = spirit_level_ui_bundle,
        .bundle_size = spirit_level_ui_bundle_size,
        .canvas_bind = UINT16_MAX,
        .visible_bind = GSP_LEVEL_BIND_PAGE,
        .home_action = GSP_LEVEL_ACT_ID_RETURN_HOME,
    };
    const mosaico_ui_v1 *ui = platform->ui;
    int result = ui->open(ui->context, &config);
    if (result == MOSAICO_OK) app_spirit_level_init(&app, platform);
    return result;
}

static int poll(void *context)
{
    return app_spirit_level_poll(context, platform->time_us(platform->context));
}

static int stop(void *context)
{
    (void)context;
    return platform->close(platform->context);
}

static const mosaico_app_v2 descriptor = {
    .abi = MOSAICO_LIFECYCLE_ABI, .size = sizeof(descriptor), .app_id = "spirit_level",
    .version = APP_VERSION, .start = start, .poll = poll, .stop = stop,
};

int app_main(int argc, char **argv)
{
    if (argc != 1 || !argv || !argv[0]) return MOSAICO_ERROR;
    const mosaico_host_v2 *host = (const void *)argv[0];
    if (host->abi != MOSAICO_LIFECYCLE_ABI || host->size < sizeof(*host) || !host->publish)
        return MOSAICO_ERROR;
    const mosaico_platform_v1 *p = host->platform;
    if (!p || p->abi != MOSAICO_PLATFORM_ABI || p->size < offsetof(mosaico_platform_v1, acceleration) + sizeof(p->acceleration) ||
        !p->time_us || !p->close || !p->acceleration) return MOSAICO_ERROR;
    const mosaico_ui_v1 *ui = p->ui;
    if (!ui || ui->abi != MOSAICO_UI_ABI || ui->size < offsetof(mosaico_ui_v1, next_event) + sizeof(ui->next_event) ||
        !ui->open || !ui->text || !ui->visible || !ui->next_event)
        return MOSAICO_ERROR;
    platform = p;
    return host->publish(host->context, &descriptor);
}
