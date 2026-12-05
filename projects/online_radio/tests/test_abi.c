#include "mosaico_app_v2.h"
#include "mosaico_platform_v1.h"
#include "mosaico_audio_v1.h"
#include "mosaico_ui_v1.h"
#include <assert.h>
const unsigned char radio_ui_bundle[1]={0};
const size_t radio_ui_bundle_size=1;
int app_main(int,char **);
static unsigned published;
static int publish(void *p,const mosaico_app_v2 *app)
{(void)p;assert(app->abi==2 && app->version==2 && app->start && app->poll && app->stop);++published;return MOSAICO_OK;}
static int close_service(void *p){(void)p;return MOSAICO_OK;}
static uint64_t clock_us(void *p){(void)p;return 0;}
static int open_audio(void *p,const char *s,uint32_t v){(void)p;(void)s;(void)v;return MOSAICO_OK;}
static int status(void *p,mosaico_audio_status_v1 *s){(void)p;(void)s;return MOSAICO_OK;}
static int volume(void *p,uint32_t v){(void)p;(void)v;return MOSAICO_OK;}
static int open_ui(void *p,const mosaico_ui_config_v1 *c){(void)p;(void)c;return MOSAICO_OK;}
static int text(void *p,uint16_t b,const char *s){(void)p;(void)b;(void)s;return MOSAICO_OK;}
static int next(void *p,uint16_t *v){(void)p;(void)v;return MOSAICO_BUSY;}
int main(void)
{
    mosaico_audio_v1 a={.abi=1,.size=sizeof(a),.open=open_audio,.status=status,.volume=volume,.close=close_service,
        .supported_formats=MOSAICO_AUDIO_FORMAT_HLS_AAC_TS};
    mosaico_ui_v1 u={.abi=1,.size=sizeof(u),.open=open_ui,.text=text,.next_event=next,.close=close_service};
    mosaico_platform_v1 p={.abi=1,.size=sizeof(p),.audio=&a,.ui=&u,.time_us=clock_us,.close=close_service};
    mosaico_host_v2 h={.abi=2,.size=sizeof(h),.publish=publish,.platform=&p};char *argv[]={(char *)&h};
    assert(app_main(0,argv)==MOSAICO_ERROR);
    p.size=offsetof(mosaico_platform_v1,audio);assert(app_main(1,argv)==MOSAICO_ERROR && !published);
    p.size=sizeof(p);p.audio=NULL;assert(app_main(1,argv)==MOSAICO_ERROR && !published);
    p.audio=&a;a.abi=2;assert(app_main(1,argv)==MOSAICO_ERROR && !published);
    a.abi=1;a.size=offsetof(mosaico_audio_v1,close);assert(app_main(1,argv)==MOSAICO_ERROR && !published);
    a.size=sizeof(a);a.open=NULL;assert(app_main(1,argv)==MOSAICO_ERROR && !published);
    a.open=open_audio;a.size=offsetof(mosaico_audio_v1,supported_formats);assert(app_main(1,argv)==MOSAICO_ERROR && !published);
    a.size=sizeof(a);a.supported_formats=MOSAICO_AUDIO_FORMAT_MP3;assert(app_main(1,argv)==MOSAICO_ERROR && !published);
    a.supported_formats=MOSAICO_AUDIO_FORMAT_HLS_AAC_TS;assert(app_main(1,argv)==MOSAICO_OK && published==1);
    return 0;
}
