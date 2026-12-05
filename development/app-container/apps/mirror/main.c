#include "mosaico_app_v2.h"
#include "mosaico_platform_v1.h"
#include <stdbool.h>
#ifndef APP_VERSION
#define APP_VERSION 1
#endif
/* Separately linked app owns protocol, endpoint selection, frame admission,
 * scaling controls, counters and lifecycle. No ESP-IDF references or host
 * receiver service entry point. Hardware/network adapters are host services. */
typedef struct {
    const mosaico_platform_v1 *platform;
    unsigned scale, displayed, rejected, fps_x100, window_frames;
    uint64_t window_us;
    mosaico_image_timing timing;
    bool started;
    char info[512];
} mirror_t;
static mirror_t instance;
static const char *scales[]={"fit","zoom","fill"};

static char *append(char *out,const char *text)
{
    while (*text) *out++=*text++;
    return out;
}
static char *number(char *out,unsigned value)
{
    char digits[10];unsigned n=0;
    do { digits[n++]=(char)('0'+value%10);value/=10; } while (value);
    while (n) *out++=digits[--n];
    return out;
}
static int publish_info(mirror_t *app)
{
    char *out=append(app->info,"{\"protocol\":1,\"device\":\"Mosaico-Screen\",\"width\":480,\"height\":480,\"stream_edge\":240,\"format\":\"image/jpeg\",\"max_frame_bytes\":262144,\"target_fps\":30,\"submitted\":");
    out=number(out,app->displayed);out=append(out,",\"submit_fps_x100\":");out=number(out,app->fps_x100);
    out=append(out,",\"rejected\":");out=number(out,app->rejected);
    out=append(out,",\"decode_us\":");out=number(out,app->timing.decode_us);
    out=append(out,",\"scale_us\":");out=number(out,app->timing.scale_us);
    out=append(out,",\"submit_us\":");out=number(out,app->timing.submit_us);
    *out++='}';*out=0;
    return app->platform->set_info(app->platform->context,app->info,scales[app->scale]);
}
/* Marker admission is app policy; the platform image driver still validates
 * dimensions/baseline format and output capacity before any hardware decode. */
static bool frame_valid(const uint8_t *p,size_t n)
{
    return p && n>=4 && n<=262144 && p[0]==0xff && p[1]==0xd8
        && p[n-2]==0xff && p[n-1]==0xd9;
}
static int start(void **context)
{
    mirror_t *app=&instance;const mosaico_platform_v1 *p=app->platform;
    *context=app;app->started=false;app->scale=0;app->displayed=0;app->rejected=0;
    app->fps_x100=0;app->window_frames=0;app->window_us=p->time_us(p->context);
    app->timing.decode_us=0;app->timing.scale_us=0;app->timing.submit_us=0;
    int result=p->open_ap(p->context,"Mosaico-Screen","88888888",6);
    if (result!=MOSAICO_OK) return result;
    result=p->open_http(p->context,8080,"/frame","image/jpeg","/info","X-Mosaico-Scale",262144);
    if (result!=MOSAICO_OK) return result;
    result=publish_info(app);
    if (result==MOSAICO_OK) app->started=true;
    return result;
}
static int poll(void *context)
{
    mirror_t *app=context;const mosaico_platform_v1 *p=app->platform;
    if (!app->started) return MOSAICO_ERROR;
    uint32_t events=p->input_events(p->context);
    if (events&MOSAICO_INPUT_CLICK) app->scale=(app->scale+1)%3;
    if (events&MOSAICO_INPUT_DOUBLE_CLICK) (void)p->consumer_key(p->context,0xe9);
    const uint8_t *bytes=NULL;size_t size=0;
    int result=p->take_upload(p->context,&bytes,&size);
    if (result==MOSAICO_OK) {
        if (frame_valid(bytes,size)) {
            result=p->present_jpeg(p->context,bytes,size,&app->timing);
            if (result==MOSAICO_OK) { ++app->displayed;++app->window_frames; }
            else if (result!=MOSAICO_BUSY) ++app->rejected;
        } else ++app->rejected;
        if (p->release_upload(p->context,bytes)!=MOSAICO_OK) return MOSAICO_ERROR;
    } else if (result!=MOSAICO_BUSY) return MOSAICO_ERROR;
    uint64_t now=p->time_us(p->context),elapsed=now-app->window_us;
    if (elapsed>=2000000) {
        uint32_t delta=elapsed>UINT32_MAX ? UINT32_MAX : (uint32_t)elapsed;
        app->fps_x100=app->window_frames*100000u/(delta/1000u);
        app->window_frames=0;app->window_us=now;
    }
    return publish_info(app);
}
static int stop(void *context)
{
    mirror_t *app=context;
    int result=app->platform->close(app->platform->context);
    if (result==MOSAICO_OK) app->started=false;
    return result;
}
static const mosaico_app_v2 descriptor={.abi=2,.size=sizeof(mosaico_app_v2),
    .app_id="mirror",.version=APP_VERSION,.start=start,.poll=poll,.stop=stop};
int app_main(int argc,char **argv)
{
    if (argc!=1 || !argv) return MOSAICO_ERROR;
    const mosaico_host_v2 *host=(const void *)argv[0];
    if (!host || host->abi!=2 || host->size<sizeof(*host) || !host->publish || !host->platform)
        return MOSAICO_ERROR;
    const mosaico_platform_v1 *p=host->platform;
    if (p->abi!=1 || p->size<offsetof(mosaico_platform_v1,media) || !p->open_ap || !p->open_http || !p->set_info
            || !p->take_upload || !p->release_upload || !p->present_jpeg || !p->input_events
            || !p->consumer_key || !p->time_us || !p->close) return MOSAICO_ERROR;
    instance.platform=p;
    return host->publish(host->context,&descriptor);
}
