#include "app_radio.h"
#include "radio_ui_ids.h"
#include "mosaico_platform_v1.h"
#include <stddef.h>
#ifndef APP_VERSION
#define APP_VERSION 1
#endif
static struct { const mosaico_platform_v1 *platform; app_radio_t radio; } app;
static int start(void **context)
{
    *context=&app.radio;
    extern const unsigned char radio_ui_bundle[];
    extern const size_t radio_ui_bundle_size;
    const mosaico_ui_config_v1 config={.size=sizeof(config),.bundle=radio_ui_bundle,
        .bundle_size=radio_ui_bundle_size,.canvas_bind=UI_BIND_CANVAS,
        .visible_bind=UI_BIND_CONTENT,.home_action=UI_ACTION_RETURN_HOME};
    const mosaico_platform_v1 *p=app.platform;
    const mosaico_radio_v1 *radio=p->size>=offsetof(mosaico_platform_v1,radio)+sizeof(p->radio) ? p->radio : NULL;
    if (radio && (radio->abi!=MOSAICO_RADIO_ABI || radio->size<sizeof(*radio)
        || !radio->load || !radio->open || !radio->close)) radio=NULL;
    int result=app.platform->ui->open(app.platform->ui->context,&config);
    return result==MOSAICO_OK ? app_radio_start(&app.radio,app.platform->audio,app.platform->ui,radio) : result;
}
static int poll(void *context)
{return app_radio_poll(context,app.platform->time_us(app.platform->context));}
static int stop(void *context)
{
    int result=app_radio_stop(context);
    return result==MOSAICO_OK ? app.platform->close(app.platform->context) : result;
}
static const mosaico_app_v2 descriptor={.abi=2,.size=sizeof(mosaico_app_v2),
    .app_id="online_radio",.version=APP_VERSION,.start=start,.poll=poll,.stop=stop};
int app_main(int argc,char **argv)
{
    if(argc!=1 || !argv || !argv[0])return MOSAICO_ERROR;
    const mosaico_host_v2 *h=(const void *)argv[0];
    if(h->abi!=2 || h->size<offsetof(mosaico_host_v2,platform)+sizeof(h->platform) || !h->publish || !h->platform)return MOSAICO_ERROR;
    const mosaico_platform_v1 *p=h->platform;
    if(p->abi!=1 || p->size<offsetof(mosaico_platform_v1,audio)+sizeof(p->audio) || !p->time_us || !p->close)return MOSAICO_ERROR;
    const mosaico_audio_v1 *a=p->audio;const mosaico_ui_v1 *u=p->ui;
    if(!a || a->abi!=1 || a->size<sizeof(*a) || !(a->supported_formats&MOSAICO_AUDIO_FORMAT_HLS_AAC_TS)
        || !a->open || !a->status || !a->volume || !a->close
        || !u || u->abi!=1 || u->size<sizeof(*u) || !u->open || !u->text || !u->next_event || !u->close)return MOSAICO_ERROR;
    app.platform=p;return h->publish(h->context,&descriptor);
}
