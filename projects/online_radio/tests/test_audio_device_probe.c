#include "mosaico_app_v2.h"
#include "mosaico_platform_v1.h"
#include "mosaico_audio_v1.h"
#include <assert.h>
#include <string.h>
int app_main(int,char **);
static const mosaico_app_v2 *app;
static unsigned closes,busy,open_fail;static uint64_t now;
static int publish(void *p,const mosaico_app_v2 *a){(void)p;app=a;return 0;}
static uint64_t clock_us(void *p){(void)p;return now;}
static int open_audio(void *p,const char *url,uint32_t volume){(void)p;assert(strstr(url,"/fm876.m3u8") && volume==40);return open_fail ? -1 : 0;}
static int status(void *p,mosaico_audio_status_v1 *s){(void)p;s->state=MOSAICO_AUDIO_PLAYING;return 0;}
static int close_audio(void *p){(void)p;if(busy){--busy;return 1;}return 0;}
static int close_platform(void *p){(void)p;++closes;return 0;}
int main(void){
 mosaico_audio_v1 a={.abi=1,.size=sizeof(a),.open=open_audio,.status=status,.close=close_audio,
    .supported_formats=MOSAICO_AUDIO_FORMAT_HLS_AAC_TS};
 mosaico_platform_v1 p={.abi=1,.size=sizeof(p),.audio=&a,.time_us=clock_us,.close=close_platform};
 mosaico_host_v2 h={.abi=2,.size=sizeof(h),.platform=&p,.publish=publish};char *argv[]={(char *)&h};void *ctx;
 assert(app_main(1,argv)==0 && app);assert(app->start(&ctx)==0);assert(app->poll(ctx)==0);
 now=180000001;assert(app->poll(ctx)==-1);busy=1;assert(app->stop(ctx)==1 && !closes);assert(app->stop(ctx)==0 && closes==1);
 open_fail=1;assert(app->start(&ctx)==-1);assert(app->stop(ctx)==0 && closes==2);
 a.size=0;assert(app_main(1,argv)==-1);return 0;
}
