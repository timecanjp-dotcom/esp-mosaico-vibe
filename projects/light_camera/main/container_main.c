#include "app_camera_ui.h"
#include "camera_ui_ids.h"
#include "mosaico_platform_v1.h"
#include <stddef.h>
#ifndef APP_VERSION
#define APP_VERSION 1
#endif
static struct { const mosaico_platform_v1 *platform; app_camera_t camera; app_camera_ui_t ui; } app;
static int start(void **context)
{
    *context=&app.camera;
    extern const unsigned char camera_ui_bundle[];
    extern const size_t camera_ui_bundle_size;
    const mosaico_ui_config_v1 config={.size=sizeof(config),.bundle=camera_ui_bundle,
        .bundle_size=camera_ui_bundle_size,.canvas_bind=UI_BIND_VIDEO_CANVAS,
        .visible_bind=UI_BIND_VIDEO_VISIBLE,.home_action=UI_ACTION_RETURN_HOME};
    int result=app.platform->ui->open(app.platform->ui->context,&config);
    if(result!=MOSAICO_OK)return result;
    app_camera_ui_init(&app.ui,app.platform->ui,app.platform->media);
    return app_camera_start(&app.camera,app.platform->media,&app.ui.output);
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
    if (p->abi!=1 || p->size<offsetof(mosaico_platform_v1,ui)+sizeof(p->ui)
        || !p->input_events || !p->time_us || !p->close || !p->media) return MOSAICO_ERROR;
    const mosaico_media_v1 *m=p->media;
    if (m->abi!=1 || m->size<offsetof(mosaico_media_v1,close)+sizeof(m->close) || !m->open_camera || !m->take_frame
        || !m->return_frame || !m->present_frame || !m->encode_frame || !m->begin_file
        || !m->write_file || !m->finish_file || !m->free_bytes || !m->actions
        || !m->close
        || m->size<offsetof(mosaico_media_v1,camera_filter_count)+sizeof(m->camera_filter_count)
        || m->camera_filter_count<CAMERA_FILTERS
        || m->size<offsetof(mosaico_media_v1,close_review)+sizeof(m->close_review)
        || !m->open_review || !m->poll_review || !m->close_review
        || m->size<offsetof(mosaico_media_v1,flip_camera)+sizeof(m->flip_camera) || !m->flip_camera) return MOSAICO_ERROR;
    if(m->size<offsetof(mosaico_media_v1,review_view)+sizeof(m->review_view)
        || !m->share_view || !m->review_view)return MOSAICO_ERROR;
    const mosaico_ui_v1 *u=p->ui;
    if(!u || u->abi!=MOSAICO_UI_ABI || u->size<offsetof(mosaico_ui_v1,close)+sizeof(u->close)
        || !u->open || !u->text || !u->visible || !u->next_event || !u->close)return MOSAICO_ERROR;
    app.platform=p;
    return h->publish(h->context,&descriptor);
}
