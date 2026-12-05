#include "app_radio.h"
#include "radio_ui_ids.h"
#include "mosaico_radio_presets.h"
#include "gsp_sim_bridge.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static struct {
    esp_gsp_handle_t ui;
    app_radio_t radio;
    mosaico_audio_v1 audio;
    mosaico_ui_v1 scene;
    mosaico_radio_v1 manager;
    bool modified;
    uint16_t events[16];unsigned read,write,drain;
    uint64_t opened;
    mosaico_audio_status_v1 status;
    void *timer;bool home;
} sim;
static int open_audio(void *p,const char *url,uint32_t volume)
{
    (void)p;
    if (sim.modified && strcmp(url,"https://example.test/live.mp3")) return MOSAICO_ERROR;
    if(getenv("RADIO_SIM_NO_WIFI"))return MOSAICO_ERROR;
    sim.opened=gsp_sim_bridge_time_ms();
    sim.status=(mosaico_audio_status_v1){.state=MOSAICO_AUDIO_CONNECTING,.volume=volume};return MOSAICO_OK;
}
static int status(void *p,mosaico_audio_status_v1 *out)
{
    (void)p;
    if(gsp_sim_bridge_time_ms()-sim.opened>500) {
        sim.status.state=getenv("RADIO_SIM_STREAM_ERROR") ? MOSAICO_AUDIO_ERROR : MOSAICO_AUDIO_PLAYING;
        sim.status.pcm_bytes+=4096;
    }
    *out=sim.status;return MOSAICO_OK;
}
static int volume(void *p,uint32_t value){(void)p;sim.status.volume=value;return MOSAICO_OK;}
static int close_audio(void *p)
{
    (void)p;if(sim.status.state==MOSAICO_AUDIO_IDLE)return MOSAICO_OK;
    if(++sim.drain<3)return MOSAICO_BUSY;
    sim.drain=0;sim.status.state=MOSAICO_AUDIO_IDLE;return MOSAICO_OK;
}
static int load_catalog(void *p,mosaico_radio_catalog *out)
{
    (void)p;
#define SIM_STATION(name,frequency,detail,url) {name,url},
    static const mosaico_radio_station presets[]={MOSAICO_RADIO_PRESETS(SIM_STATION)};
#undef SIM_STATION
    if (sim.modified) {
        out->count=1;
        out->stations[0]=(mosaico_radio_station){"测试电台","https://example.test/live.mp3"};
    } else {
        out->count=sizeof(presets)/sizeof(presets[0]);
        memcpy(out->stations,presets,sizeof(presets));
    }
    return MOSAICO_OK;
}
static int open_manager(void *p,char password[MOSAICO_RADIO_PASSWORD_BYTES])
{
    (void)p;
    if (sim.status.state!=MOSAICO_AUDIO_IDLE) return MOSAICO_ERROR;
    strcpy(password,"demo-password");return MOSAICO_OK;
}
static int close_manager(void *p)
{ (void)p;sim.modified=true;return MOSAICO_OK; }
static int text(void *p,uint16_t bind,const char *value)
{(void)p;return esp_gsp_set_text(sim.ui,bind,value)==ESP_GSP_OK ? MOSAICO_OK : MOSAICO_BUSY;}
static int next_event(void *p,uint16_t *action)
{(void)p;if(sim.read==sim.write)return MOSAICO_BUSY;*action=sim.events[sim.read++%16];return MOSAICO_OK;}
static void event(esp_gsp_handle_t ui,const esp_gsp_event_t *e,void *context)
{
    (void)ui;(void)context;if(e->type!=ESP_GSP_EVENT_CALL)return;
    if(e->action_id==UI_ACTION_RETURN_HOME){sim.home=true;return;}
    if(sim.write-sim.read<16)sim.events[sim.write++%16]=e->action_id;
}
static void tick(esp_gsp_handle_t ui,void *context)
{
    (void)ui;(void)context;
    if(sim.home)(void)app_radio_stop(&sim.radio);
    else (void)app_radio_poll(&sim.radio,gsp_sim_bridge_time_ms()*1000);
    const char *path=getenv("RADIO_SIM_STATE");if(!path)return;
    FILE *f=fopen(path,"w");if(!f)return;
    fprintf(f,"{\"station\":%u,\"state\":%u,\"volume\":%u,\"active\":%s,\"home\":%s,\"managing\":%s,\"count\":%u}\n",
            sim.radio.station,sim.radio.state,sim.radio.volume,sim.radio.active ? "true" : "false",
            sim.home ? "true" : "false",sim.radio.managing ? "true" : "false",sim.radio.catalog.count);
    fclose(f);
}
esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    sim.ui=ui;
    sim.audio=(mosaico_audio_v1){.abi=1,.size=sizeof(sim.audio),.open=open_audio,.status=status,.volume=volume,.close=close_audio,
        .supported_formats=MOSAICO_AUDIO_FORMAT_MP3|MOSAICO_AUDIO_FORMAT_HLS_AAC_TS};
    sim.scene=(mosaico_ui_v1){.abi=1,.size=sizeof(sim.scene),.text=text,.next_event=next_event};
    sim.manager=(mosaico_radio_v1){.abi=MOSAICO_RADIO_ABI,.size=sizeof(sim.manager),.load=load_catalog,.open=open_manager,.close=close_manager};
    if(esp_gsp_on_event(ui,event,NULL)!=ESP_GSP_OK || app_radio_start(&sim.radio,&sim.audio,&sim.scene,&sim.manager)!=MOSAICO_OK)return ESP_GSP_FAIL;
    sim.timer=esp_gsp_timer_create(ui,50,tick,NULL);return sim.timer ? ESP_GSP_OK : ESP_GSP_ERR_NO_MEM;
}
void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    if(sim.timer)esp_gsp_timer_delete(ui,sim.timer);
    while(app_radio_stop(&sim.radio)==MOSAICO_BUSY){}
}
