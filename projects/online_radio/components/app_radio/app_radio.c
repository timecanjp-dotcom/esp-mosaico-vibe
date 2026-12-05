#include "app_radio.h"
#include "radio_ui_ids.h"
#include "mosaico_radio_presets.h"

#define PRESET(name,frequency,detail,url) {name,frequency,detail,url},
static const struct {const char *name,*frequency,*detail,*url;} presets[]={
    MOSAICO_RADIO_PRESETS(PRESET)
};
#undef PRESET
enum { PRESET_COUNT=sizeof(presets)/sizeof(presets[0]) };
static void copy_text(char *dest,const char *source)
{ while ((*dest++=*source++)) {} }
static bool same_text(const char *a,const char *b)
{ while (*a && *a==*b) { ++a;++b; } return *a==*b; }
static bool supported_glyph(const char *value,unsigned length)
{
    const char *glyph=RADIO_STATION_CHARSET;
    while (*glyph) {
        unsigned i=0;
        while (i<length && value[i]==glyph[i]) ++i;
        if (i==length) return true;
        do { ++glyph; } while (((unsigned char)*glyph&0xc0)==0x80);
    }
    return false;
}
static const char *display_name(app_radio_t *s,const char *name)
{
    char *out=s->name_text;
    unsigned width=0;
    bool visible=false;
    while (*name) {
        unsigned n=1;
        while (((unsigned char)name[n]&0xc0)==0x80) ++n;
        unsigned glyph_width=n==1 ? 2 : 3;
        if (width+glyph_width>(name[n] ? 39u : 42u)) {
            copy_text(out,"…");return visible ? s->name_text : "自定义电台";
        }
        width+=glyph_width;
        if (supported_glyph(name,n)) {
            if (*name!=' ') visible=true;
            for (unsigned i=0;i<n;++i) *out++=name[i];
        } else {
            *out++='?';
        }
        name+=n;
    }
    *out=0;
    return visible ? s->name_text : "自定义电台";
}
static char *number(char *out,unsigned value)
{
    if (value>=10) *out++=(char)('0'+value/10);
    *out++=(char)('0'+value%10);
    return out;
}
static void load_catalog(app_radio_t *s)
{
    s->catalog.count=0;s->station=0;
    s->load_failed=false;
    if (s->radio) {
        s->load_failed=s->radio->load(s->radio->context,&s->catalog)!=MOSAICO_OK
            || s->catalog.count>MOSAICO_RADIO_STATIONS;
        if (s->load_failed) s->catalog.count=0;
    } else {
        for (unsigned i=0;i<PRESET_COUNT;++i) {
            copy_text(s->catalog.stations[i].name,presets[i].name);
            copy_text(s->catalog.stations[i].url,presets[i].url);
        }
        s->catalog.count=PRESET_COUNT;
    }
}
enum { CONNECT_TIMEOUT_US=45000000,STALL_TIMEOUT_US=20000000 };
static void play(app_radio_t *s,uint64_t now_us)
{
    s->failed=false;s->last_bytes=0;s->progress_us=now_us;s->restart=false;
    int result=s->audio->open(s->audio->context,s->catalog.stations[s->station].url,s->volume);
    s->active=result==MOSAICO_OK;s->failed=!s->active;
    s->start_failed=!s->active;
    s->state=s->active ? MOSAICO_AUDIO_CONNECTING : MOSAICO_AUDIO_ERROR;
}
static int render(app_radio_t *s)
{
    static const char *states[]={"准备收听","正在连接电台…","正在播放","电台连接中断 请重试","正在停止…"};
    if(s->painted && s->state==s->painted_state && s->volume==s->painted_volume && s->station==s->painted_station
        && s->start_failed==s->painted_start_failed)return MOSAICO_OK;
    char *out=s->volume_text;const char *prefix="音量 ";while(*prefix)*out++=*prefix++;
    if(s->volume==100)*out++='1';
    if(s->volume>=10)*out++=(char)('0'+s->volume/10%10);
    *out++=(char)('0'+s->volume%10);*out++='%';*out=0;
    int result=s->ui->text(s->ui->context,UI_BIND_VOLUME,s->volume_text);
    const char *name="暂无电台",*frequency="在线电台",*detail="用手机添加电台";
    const char *status=s->state==MOSAICO_AUDIO_ERROR && s->start_failed ? "播放未启动 请重试" : states[s->state];
    const char *toggle=s->closing ? "请稍候" : s->active ? "停止" : s->failed ? "重试" : "播放";
    if (s->catalog.count) {
        const mosaico_radio_station *station=&s->catalog.stations[s->station];
        name=display_name(s,station->name);detail="在线直播";
        for (unsigned i=0;i<PRESET_COUNT;++i) {
            if (same_text(station->url,presets[i].url)) {
                frequency=presets[i].frequency;detail=presets[i].detail;break;
            }
        }
    } else {
        status=s->load_failed ? "电台读取失败" : "请先添加电台";
        toggle="手机管理";
    }
    if (s->manage_failed) status=s->radio ? "管理连接失败 请重试" : "手机管理需要更新容器";
    if (s->managing) {
        frequency="连接热点 · 下方为密码";
        name=MOSAICO_RADIO_SSID;detail=s->password;
        status="在手机 App 中管理电台";toggle="完成";
    }
    char index[9];char *tail=number(index,s->catalog.count ? s->station+1 : 0);
    *tail++=' ';*tail++='/';*tail++=' ';*number(tail,s->catalog.count)=0;
    if(result==MOSAICO_OK)result=s->ui->text(s->ui->context,UI_BIND_STATUS,status);
    if(result==MOSAICO_OK)result=s->ui->text(s->ui->context,UI_BIND_TOGGLE_TEXT,toggle);
    if(result==MOSAICO_OK)result=s->ui->text(s->ui->context,UI_BIND_STATION_NAME,name);
    if(result==MOSAICO_OK)result=s->ui->text(s->ui->context,UI_BIND_STATION_FREQUENCY,frequency);
    if(result==MOSAICO_OK)result=s->ui->text(s->ui->context,UI_BIND_STATION_DETAIL,detail);
    if(result==MOSAICO_OK)result=s->ui->text(s->ui->context,UI_BIND_STATION_INDEX,index);
    if(result==MOSAICO_OK){s->painted=true;s->painted_state=s->state;s->painted_volume=s->volume;s->painted_station=s->station;s->painted_start_failed=s->start_failed;}
    return result==MOSAICO_BUSY ? MOSAICO_OK : result;
}
int app_radio_start(app_radio_t *s,const mosaico_audio_v1 *audio,const mosaico_ui_v1 *ui,const mosaico_radio_v1 *radio)
{
    if(!s || !audio || !ui)return MOSAICO_ERROR;
    unsigned char *bytes=(unsigned char *)s;
    for(unsigned i=0;i<sizeof(*s);++i)bytes[i]=0;
    s->audio=audio;s->ui=ui;s->radio=radio;s->volume=60;load_catalog(s);return render(s);
}
static int drain(app_radio_t *s)
{
    if(!s || !s->audio)return MOSAICO_OK;
    int result=s->audio->close(s->audio->context);
    if(result==MOSAICO_OK){s->active=false;s->closing=false;}
    return result;
}
int app_radio_stop(app_radio_t *s)
{
    if (!s) return MOSAICO_OK;
    s->restart=false;s->manage_requested=false;
    if (s->radio && (s->managing || s->manage_close)) {
        int result=s->radio->close(s->radio->context);
        if (result!=MOSAICO_OK) return result;
        s->managing=false;s->manage_close=false;
    }
    return drain(s);
}
static void request_management(app_radio_t *s)
{
    if (s->managing) { s->manage_close=true;return; }
    if (s->manage_close) return;
    s->painted=false;
    s->manage_failed=!s->radio;
    if (!s->radio) return;
    s->manage_requested=true;s->restart=false;s->closing=s->active;
}

static int update_management(app_radio_t *s)
{
    if (s->manage_close) {
        int result=s->radio->close(s->radio->context);
        if (result==MOSAICO_BUSY) return MOSAICO_OK;
        if (result!=MOSAICO_OK) return result;
        s->manage_close=false;s->managing=false;s->painted=false;
        s->password[0]=0;
        load_catalog(s);
    }
    if (s->manage_requested && !s->active && !s->closing) {
        s->manage_requested=false;s->painted=false;
        s->failed=false;s->state=MOSAICO_AUDIO_IDLE;
        s->managing=s->radio->open(s->radio->context,s->password)==MOSAICO_OK;
        s->manage_failed=!s->managing;
        s->manage_close=!s->managing;
    }
    return MOSAICO_OK;
}

int app_radio_poll(app_radio_t *s,uint64_t now_us)
{
    for(unsigned i=0;i<16;++i) {
        uint16_t action;int result=s->ui->next_event(s->ui->context,&action);
        if(result==MOSAICO_BUSY)break;
        if(result!=MOSAICO_OK)return result;
        if (action==UI_ACTION_TOGGLE && (s->managing || !s->catalog.count)) {
            request_management(s);
            continue;
        }
        if (s->managing || s->manage_requested || s->manage_close) continue;
        if (s->manage_failed) { s->manage_failed=false;s->painted=false; }
        if(action==UI_ACTION_TOGGLE && !s->closing) {
            if(s->active){s->closing=true;s->failed=false;s->restart=false;}
            else play(s,now_us);
        } else if((action==UI_ACTION_PREVIOUS || action==UI_ACTION_NEXT) && !s->closing && s->catalog.count) {
            unsigned count=s->catalog.count;
            s->station=action==UI_ACTION_NEXT ? (s->station+1)%count : (s->station+count-1)%count;
            s->failed=false;s->restart=s->active;s->closing=s->active;
            if(!s->active)s->state=MOSAICO_AUDIO_IDLE;
        } else if(action==UI_ACTION_QUIETER || action==UI_ACTION_LOUDER) {
            unsigned next=action==UI_ACTION_LOUDER ? (s->volume>=90 ? 100 : s->volume+10) : (s->volume<=10 ? 0 : s->volume-10);
            if(!s->active || s->audio->volume(s->audio->context,next)==MOSAICO_OK)s->volume=next;
        }
    }
    if(s->active && !s->closing) {
        mosaico_audio_status_v1 status;
        if(s->audio->status(s->audio->context,&status)!=MOSAICO_OK || status.state>MOSAICO_AUDIO_STOPPING)return MOSAICO_ERROR;
        s->state=status.state;
        if(status.pcm_bytes!=s->last_bytes){s->last_bytes=status.pcm_bytes;s->progress_us=now_us;}
        uint64_t budget=status.state==MOSAICO_AUDIO_CONNECTING ? CONNECT_TIMEOUT_US : STALL_TIMEOUT_US;
        if(status.state==MOSAICO_AUDIO_ERROR || now_us-s->progress_us>budget) {
            s->failed=true;s->closing=true;
        }
    }
    if(s->closing) {
        int result=drain(s);
        if(result!=MOSAICO_OK && result!=MOSAICO_BUSY)return result;
        s->state=s->closing ? MOSAICO_AUDIO_STOPPING : s->failed ? MOSAICO_AUDIO_ERROR : MOSAICO_AUDIO_IDLE;
        if(!s->closing && s->restart)play(s,now_us);
    }
    int managed=update_management(s);
    return managed==MOSAICO_OK ? render(s) : managed;
}
