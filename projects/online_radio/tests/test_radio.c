#include "app_radio.h"
#include "radio_ui_ids.h"
#include <assert.h>
#include <string.h>
static unsigned opens,closes,busy,fail_open,fail_stream;
static uint16_t action;static bool queued;
static mosaico_audio_status_v1 status;
static char volume_text[64];
static int open_audio(void *p,const char *url,uint32_t volume)
{(void)p;assert(!strncmp(url,"https://",8));++opens;status=(mosaico_audio_status_v1){.state=MOSAICO_AUDIO_CONNECTING,.volume=volume};return fail_open ? MOSAICO_ERROR : MOSAICO_OK;}
static int get_status(void *p,mosaico_audio_status_v1 *out)
{(void)p;*out=status;if(fail_stream)out->state=MOSAICO_AUDIO_ERROR;return MOSAICO_OK;}
static int volume(void *p,uint32_t value){(void)p;assert(value<=100);status.volume=value;return MOSAICO_OK;}
static int close_audio(void *p){(void)p;++closes;if(busy){--busy;return MOSAICO_BUSY;}return MOSAICO_OK;}
static int text(void *p,uint16_t bind,const char *value)
{(void)p;assert(value && *value);if(bind==UI_BIND_VOLUME){assert(strlen(value)<sizeof(volume_text));strcpy(volume_text,value);}return MOSAICO_OK;}
static int next(void *p,uint16_t *value){(void)p;if(!queued)return MOSAICO_BUSY;queued=false;*value=action;return MOSAICO_OK;}
static void tap(app_radio_t *s,uint16_t value,uint64_t time){action=value;queued=true;assert(app_radio_poll(s,time)==MOSAICO_OK);}
int main(void)
{
    mosaico_audio_v1 audio={.open=open_audio,.status=get_status,.volume=volume,.close=close_audio};
    mosaico_ui_v1 ui={.text=text,.next_event=next};app_radio_t s;
    assert(app_radio_start(&s,&audio,&ui,NULL)==MOSAICO_OK && s.volume==60);
    assert(!strcmp(volume_text,"音量 60%"));
    fail_open=1;tap(&s,UI_ACTION_TOGGLE,1);assert(s.failed && !s.active && s.state==MOSAICO_AUDIO_ERROR);
    fail_open=0;tap(&s,UI_ACTION_TOGGLE,2);assert(s.active && opens==2);
    status.state=MOSAICO_AUDIO_PLAYING;status.pcm_bytes=4096;
    assert(app_radio_poll(&s,3)==MOSAICO_OK && s.state==MOSAICO_AUDIO_PLAYING);
    for(unsigned i=0;i<20;++i)tap(&s,UI_ACTION_LOUDER,4+i);
    assert(s.volume==100);
    assert(!strcmp(volume_text,"音量 100%"));
    for(unsigned i=0;i<20;++i)tap(&s,UI_ACTION_QUIETER,30+i);
    assert(s.volume==0);
    assert(!strcmp(volume_text,"音量 0%"));
    busy=2;tap(&s,UI_ACTION_TOGGLE,60);assert(s.active && s.closing);
    tap(&s,UI_ACTION_TOGGLE,61);assert(opens==2 && s.active);
    assert(app_radio_poll(&s,62)==MOSAICO_OK && !s.active && !s.closing && s.state==MOSAICO_AUDIO_IDLE);
    tap(&s,UI_ACTION_TOGGLE,70);fail_stream=1;busy=1;
    assert(app_radio_poll(&s,71)==MOSAICO_OK && s.closing);
    assert(app_radio_poll(&s,72)==MOSAICO_OK && !s.active && s.failed);
    fail_stream=0;tap(&s,UI_ACTION_TOGGLE,80);assert(s.active);
    assert(app_radio_poll(&s,15000081)==MOSAICO_OK && s.active && !s.failed);
    assert(app_radio_poll(&s,45000081)==MOSAICO_OK && !s.active && s.failed);
    tap(&s,UI_ACTION_TOGGLE,16000000);busy=1;
    assert(app_radio_stop(&s)==MOSAICO_BUSY && s.active);
    assert(app_radio_stop(&s)==MOSAICO_OK && !s.active && closes>=7);
    /* Stopped selection wraps without sound; live switching must drain first. */
    unsigned before=opens;
    tap(&s,UI_ACTION_PREVIOUS,17000000);assert(s.station==2 && !s.active && opens==before);
    tap(&s,UI_ACTION_NEXT,17000001);assert(s.station==0 && !s.active);
    tap(&s,UI_ACTION_TOGGLE,17000002);before=opens;busy=2;
    tap(&s,UI_ACTION_NEXT,17000003);assert(s.station==1 && s.closing && s.restart && opens==before);
    tap(&s,UI_ACTION_NEXT,17000004);assert(s.station==1 && opens==before);
    assert(app_radio_poll(&s,17000005)==MOSAICO_OK && s.active && !s.closing && opens==before+1);
    busy=2;tap(&s,UI_ACTION_NEXT,17000006);before=opens;
    assert(app_radio_stop(&s)==MOSAICO_BUSY && !s.restart);
    assert(app_radio_stop(&s)==MOSAICO_OK && !s.active && opens==before);
    return 0;
}
