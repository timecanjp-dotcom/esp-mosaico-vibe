#include "app_camera.h"
#include "mosaico_platform_v1.h"
#include <stddef.h>
#ifndef APP_VERSION
#define APP_VERSION 1
#endif
static struct { const mosaico_platform_v1 *platform; app_camera_t camera; } app;
static int start(void **context)
{
    *context=&app.camera;
    return app_camera_start(&app.camera,app.platform->media);
}
static int poll(void *context)
{
    return app_camera_poll(context,app.platform->input_events(app.platform->context),
                           app.platform->time_us(app.platform->context));
}
static int stop(void *context)
{
    int result=app_camera_stop(context);
    return result==MOSAICO_OK ? app.platform->close(app.platform->context) : result;
}
static const mosaico_app_v2 descriptor={.abi=2,.size=sizeof(mosaico_app_v2),
    .app_id="light_camera",.version=APP_VERSION,.start=start,.poll=poll,.stop=stop};
int app_main(int argc,char **argv)
{
    if (argc!=1 || !argv || !argv[0]) return MOSAICO_ERROR;
    const mosaico_host_v2 *h=(const void *)argv[0];
    if (h->abi!=2 || h->size<offsetof(mosaico_host_v2,platform)+sizeof(h->platform)
        || !h->publish || !h->platform) return MOSAICO_ERROR;
    const mosaico_platform_v1 *p=h->platform;
    if (p->abi!=1 || p->size<offsetof(mosaico_platform_v1,media)+sizeof(p->media)
        || !p->input_events || !p->time_us || !p->close || !p->media) return MOSAICO_ERROR;
    const mosaico_media_v1 *m=p->media;
    if (m->abi!=1 || m->size<offsetof(mosaico_media_v1,close)+sizeof(m->close) || !m->open_camera || !m->take_frame
        || !m->return_frame || !m->present_frame || !m->encode_frame || !m->begin_file
        || !m->write_file || !m->finish_file || !m->free_bytes || !m->actions
        || !m->show_camera || !m->close) return MOSAICO_ERROR;
    app.platform=p;
    return h->publish(h->context,&descriptor);
}
