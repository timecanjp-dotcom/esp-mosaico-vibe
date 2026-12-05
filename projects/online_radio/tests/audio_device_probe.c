/* Hardware-only fixture: auto-start one public station through the real host
 * service, then join it. No firmware, NVS or direct peripheral access. */
#include "mosaico_app_v2.h"
#include "mosaico_platform_v1.h"
#include "mosaico_audio_v1.h"
#include <stddef.h>
static const mosaico_platform_v1 *platform;
static uint64_t started;
static int start(void **context)
{
    *context=(void *)platform;
    started=platform->time_us(platform->context);
    return platform->audio->open(platform->audio->context,
        "https://brtv-radiolive.rbc.cn/alive/fm876.m3u8",40);
}
static int poll(void *context)
{
    (void)context;mosaico_audio_status_v1 state;
    int result=platform->audio->status(platform->audio->context,&state);
    if(result!=MOSAICO_OK || state.state==MOSAICO_AUDIO_ERROR)return MOSAICO_ERROR;
    return platform->time_us(platform->context)-started>180000000 ? MOSAICO_ERROR : MOSAICO_OK;
}
static int stop(void *context)
{
    (void)context;int result=platform->audio->close(platform->audio->context);
    return result==MOSAICO_OK ? platform->close(platform->context) : result;
}
static const mosaico_app_v2 app={.abi=2,.size=sizeof(app),.app_id="radio_probe",.version=11,
    .start=start,.poll=poll,.stop=stop};
int app_main(int argc,char **argv)
{
    if(argc!=1 || !argv || !argv[0])return MOSAICO_ERROR;
    const mosaico_host_v2 *h=(const void *)argv[0];
    if(h->abi!=2 || h->size<sizeof(*h) || !h->platform || !h->publish)return MOSAICO_ERROR;
    platform=h->platform;
    if(platform->abi!=1 || platform->size<offsetof(mosaico_platform_v1,audio)+sizeof(platform->audio)
        || !platform->time_us || !platform->close || !platform->audio)return MOSAICO_ERROR;
    const mosaico_audio_v1 *a=platform->audio;
    if(a->abi!=1 || a->size<sizeof(*a) || !(a->supported_formats&MOSAICO_AUDIO_FORMAT_HLS_AAC_TS)
        || !a->open || !a->status || !a->close)return MOSAICO_ERROR;
    return h->publish(h->context,&app);
}
