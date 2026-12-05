#include "app_shell.h"
#include "mosaico_hotspot.h"
#include "gsp_sim_bridge.h"
#include "app_camera.h"
#include "platform_pixels.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* Explicit simulator fixture, not an installed mirror app or device Wi-Fi. */
static struct {
    app_shell_handle_t ui;
    app_shell_snapshot_t snapshot;
    uint64_t ready_at;
    shell_page_t destination;
    uint64_t headphones_ready_at;
    bool headphones_fail;
    bool fail_start, fail_stop, prefetch_stalls;
    uint32_t exported_revision;
    esp_gsp_handle_t engine;
    uint16_t *video_pixels;
    bool video_shown;
    bool camera_case,camera_active,camera_borrowed;
    app_camera_t camera;
    mosaico_media_v1 media;
    mosaico_camera_view camera_view;
    uint32_t camera_actions;
    uint16_t *camera_display,*saved_photos[4];
    unsigned photo_count,review_index;bool reviewing,review_painted,front;
} fixture;
static uint64_t now(void *context) { (void)context; return gsp_sim_bridge_time_ms(); }
static bool open_mirror(void *context)
{
    (void)context;
    if (fixture.snapshot.page!=SHELL_HOME || !fixture.snapshot.mirror_installed) return false;
    if (!strcmp(fixture.snapshot.app_name,"mirror")) {
        fixture.snapshot.connections.wifi.ap_active=true;
        strcpy(fixture.snapshot.hotspot_password,"example23456");
    }
    fixture.snapshot.page=SHELL_OPENING; ++fixture.snapshot.revision;
    fixture.ready_at=now(NULL)+250; fixture.destination=SHELL_WAITING;
    fprintf(stderr,"shell_sim: opening (simulated app)\n");
    return true;
}
static bool home(void *context)
{
    (void)context;
    if (fixture.snapshot.page==SHELL_HOME) return true;
    if (fixture.snapshot.page>=SHELL_INSTALL) {
        fixture.snapshot.page=SHELL_HOME;fixture.snapshot.error=SHELL_ERROR_NONE;
        ++fixture.snapshot.revision;return true;
    }
    fixture.snapshot.page=SHELL_STOPPING; ++fixture.snapshot.revision;
    fixture.ready_at=now(NULL)+250; fixture.destination=SHELL_HOME;
    fprintf(stderr,"shell_sim: stopping (simulated resource drain)\n");
    return true;
}
static bool select_app(void *context,const char *id,bool edit)
{
    (void)context;
    bool found=false;
    for(unsigned i=0;i<SHELL_APPS_PER_PAGE;++i)
        if(!strcmp(id,fixture.snapshot.apps[i]) || !strcmp(id,fixture.snapshot.adjacent_apps[0][i])
           || !strcmp(id,fixture.snapshot.adjacent_apps[1][i]))found=true;
    if(!found || fixture.snapshot.page!=SHELL_HOME)return false;
    strcpy(fixture.snapshot.app_name,id);
    if(edit) {fixture.snapshot.page=SHELL_MANAGE;++fixture.snapshot.revision;return true;}
    return open_mirror(context);
}
static void pagination_fixture(unsigned offset)
{
    static const char *const apps[]={
        "light_camera","mirror","motion_camera","online_radio","spirit_level","voice_recorder",
        "hourglass","app_7",
    };
    fixture.snapshot.app_offset=offset;
    memset(fixture.snapshot.apps,0,sizeof(fixture.snapshot.apps));
    memset(fixture.snapshot.adjacent_apps,0,sizeof(fixture.snapshot.adjacent_apps));
    for (unsigned i=0;i<fixture.snapshot.app_count;++i) {
        if (i+SHELL_APPS_PER_PAGE<offset || i>=offset+2*SHELL_APPS_PER_PAGE) continue;
        unsigned relative=i+SHELL_APPS_PER_PAGE-offset;
        unsigned slot=relative%SHELL_APPS_PER_PAGE, page=relative/SHELL_APPS_PER_PAGE;
        char *target=page==1 ? fixture.snapshot.apps[slot] : fixture.snapshot.adjacent_apps[page/2][slot];
        if (i<sizeof(apps)/sizeof(apps[0])) strcpy(target,apps[i]);
        else snprintf(target,49,"app_%u",i);
    }
    strcpy(fixture.snapshot.app_name,fixture.snapshot.apps[0]);
}
static bool prefetch_catalog(void *context,unsigned app_offset)
{
    (void)context;
    if (fixture.snapshot.page!=SHELL_HOME || fixture.snapshot.app_count<=SHELL_APPS_PER_PAGE
            || app_offset>=fixture.snapshot.app_count || app_offset%SHELL_APPS_PER_PAGE) return false;
    if (!fixture.prefetch_stalls) {
        pagination_fixture(app_offset);
        ++fixture.snapshot.revision;
    }
    return true;
}
static bool manage(void *context,shell_manage_action_t action)
{
    (void)context;
    shell_page_t page=fixture.snapshot.page;
    if (action==SHELL_HOTSPOT_TOGGLE && (page==SHELL_HOME || page==SHELL_HOTSPOT)) {
        bool *active=&fixture.snapshot.connections.wifi.ap_active;
        if(page==SHELL_HOTSPOT)*active=!*active;
        fixture.snapshot.page=SHELL_HOTSPOT;
        fixture.snapshot.error=SHELL_ERROR_NONE;
        strcpy(fixture.snapshot.hotspot_password,*active ? "example23456" : "");
    }
    else if (action==SHELL_ADD_APP && page==SHELL_HOME) fixture.snapshot.page=SHELL_INSTALL;
    else if (action==SHELL_EDIT_APPS && page==SHELL_HOME && fixture.snapshot.mirror_installed)
        fixture.snapshot.page=SHELL_MANAGE;
    else if (action==SHELL_DELETE_PROMPT && page==SHELL_MANAGE) {
        fixture.snapshot.page=SHELL_DELETE;fixture.snapshot.erase_data=false;
    } else if (action==SHELL_TOGGLE_DATA && page==SHELL_DELETE)
        fixture.snapshot.erase_data=!fixture.snapshot.erase_data;
    else if (action==SHELL_DELETE_CONFIRM && page==SHELL_DELETE) {
        fixture.snapshot.page=SHELL_HOME;--fixture.snapshot.app_count;
        fixture.snapshot.mirror_installed=fixture.snapshot.app_count!=0;
        unsigned target=0;
        while(target<SHELL_APPS_PER_PAGE && strcmp(fixture.snapshot.apps[target],fixture.snapshot.app_name))++target;
        for(unsigned i=target;i+1<SHELL_APPS_PER_PAGE;++i)strcpy(fixture.snapshot.apps[i],fixture.snapshot.apps[i+1]);
        fixture.snapshot.apps[SHELL_APPS_PER_PAGE-1][0]=0;
        strcpy(fixture.snapshot.app_name,fixture.snapshot.apps[0]);
    } else return false;
    ++fixture.snapshot.revision;return true;
}
/* Radio results below are deterministic simulator data, never real connections. */
static bool connections(void *context,shell_connection_action_t action,const char *argument)
{
    (void)context;
    app_shell_snapshot_t *s=&fixture.snapshot;
    mosaico_wifi_snapshot_t *w=&s->connections.wifi;
    mosaico_bt_snapshot_t *b=&s->connections.bluetooth;
    switch(action) {
    case CONN_SETTINGS:s->page=SHELL_SETTINGS;break;
    case CONN_WIFI:s->page=SHELL_WIFI;break;
    case CONN_BLUETOOTH:s->page=SHELL_BLUETOOTH;break;
    case CONN_BRIGHTNESS_SET:s->brightness_percent=(unsigned)strtoul(argument,NULL,10);break;
    case CONN_BACK:
        s->page=s->page==SHELL_SETTINGS ? SHELL_HOME :
            s->page==SHELL_WIFI_PASSWORD || s->page==SHELL_WIFI_FORGET ? SHELL_WIFI :
            s->page==SHELL_BT_FORGET ? SHELL_BT_DEVICE :
            (s->page==SHELL_BT_DEVICE || s->page==SHELL_HEADPHONES) ? SHELL_BLUETOOTH : SHELL_SETTINGS;break;
    case CONN_WIFI_TOGGLE:w->enabled=!w->enabled;w->state=w->enabled?MOSAICO_WIFI_IDLE:MOSAICO_WIFI_OFF;break;
    case CONN_WIFI_SCAN:break;
    case CONN_WIFI_NEXT:s->wifi_offset=0;break;
    case CONN_WIFI_SELECT:
        strcpy(s->selected_ssid,argument);
        if(!strcmp(argument,"Studio")){s->page=SHELL_WIFI_PASSWORD;break;}
        strcpy(w->ssid,argument);strcpy(w->ip,"10.0.0.8");w->state=MOSAICO_WIFI_IP_READY;w->configured=true;break;
    case CONN_WIFI_JOIN:
        if(strlen(argument)<8){s->error=SHELL_ERROR_MANAGE;++s->revision;return true;}
        strcpy(w->ssid,s->selected_ssid);strcpy(w->ip,"10.0.0.8");w->state=MOSAICO_WIFI_IP_READY;
        w->configured=true;s->page=SHELL_WIFI;break;
    case CONN_WIFI_DISCONNECT:w->ssid[0]=w->ip[0]=0;w->state=MOSAICO_WIFI_IDLE;break;
    case CONN_WIFI_FORGET_PROMPT:s->page=SHELL_WIFI_FORGET;break;
    case CONN_WIFI_FORGET_CONFIRM:w->configured=false;w->ssid[0]=w->ip[0]=0;w->state=MOSAICO_WIFI_IDLE;s->page=SHELL_WIFI;break;
    case CONN_HEADPHONES:s->page=SHELL_HEADPHONES;break;
    case CONN_HEADPHONE_SCAN:
        s->headphones.count=0;s->headphones.searched=true;s->headphones.state=APP_HEADPHONES_SCANNING;
        s->headphone_offset=0;s->headphones.error=0;
        fixture.headphones_ready_at=now(NULL)+600;break;
    case CONN_HEADPHONE_CONNECT:
        fixture.headphones_fail=!strcmp(argument,"000000000004");
        s->headphones.peer[5]=fixture.headphones_fail ? 4 : 1;
        s->headphones.state=APP_HEADPHONES_CONNECTING;
        s->headphones.error=0;fixture.headphones_ready_at=now(NULL)+600;break;
    case CONN_HEADPHONE_DISCONNECT:
        s->headphones.state=APP_HEADPHONES_IDLE;break;
    case CONN_HEADPHONE_NEXT:
        s->headphone_offset=s->headphone_offset ? 0 : SHELL_HEADPHONES_PER_PAGE;break;
    case CONN_BT_TOGGLE:b->enabled=!b->enabled;b->advertising=b->enabled;b->connected=false;break;
    case CONN_BT_ADVERTISE:
        if (argument[0]) {
            if (!s->pairing_code_plus_one ||
                strtoul(argument,NULL,10)!=s->pairing_code_plus_one) return false;
            s->pairing_code_plus_one=0;b->connected=b->encrypted=true;
            b->count=2;strcpy(b->bonded[1],"A1:B2:C3:D4:E5:F7");
        } else { b->enabled=true;b->advertising=true; }
        break;
    case CONN_BT_SELECT:strcpy(s->selected_peer,argument);s->page=SHELL_BT_DEVICE;break;
    case CONN_BT_DISCONNECT:b->connected=false;b->advertising=false;break;
    case CONN_BT_FORGET_PROMPT:s->page=SHELL_BT_FORGET;break;
    case CONN_BT_FORGET_CONFIRM:b->count=0;b->connected=false;s->page=SHELL_BLUETOOTH;break;
    default:return false;
    }
    s->error=SHELL_ERROR_NONE;++s->connections.wifi.revision;++s->revision;return true;
}
static bool read_state(void *context, app_shell_snapshot_t *out)
{
    (void)context;
    if (fixture.ready_at && now(NULL)>=fixture.ready_at) {
        fixture.ready_at=0;
        if (fixture.destination==SHELL_WAITING && fixture.fail_start) {
            fixture.snapshot.page=SHELL_HOME; fixture.snapshot.error=SHELL_ERROR_START;
        } else if (fixture.destination==SHELL_HOME && fixture.fail_stop) {
            fixture.snapshot.page=SHELL_STOPPING; fixture.snapshot.error=SHELL_ERROR_STOP;
        } else {
            fixture.snapshot.page=fixture.destination; fixture.snapshot.error=SHELL_ERROR_NONE;
        }
        if (fixture.snapshot.page==SHELL_HOME && !strcmp(fixture.snapshot.app_name,"mirror")) {
            fixture.snapshot.connections.wifi.ap_active=false;
            memset(fixture.snapshot.hotspot_password,0,sizeof(fixture.snapshot.hotspot_password));
        }
        ++fixture.snapshot.revision;
        fprintf(stderr,"shell_sim: page=%d error=%d\n",fixture.snapshot.page,fixture.snapshot.error);
    }
    if(fixture.headphones_ready_at && now(NULL)>=fixture.headphones_ready_at) {
        fixture.headphones_ready_at=0;
        app_headphones_snapshot_t *h=&fixture.snapshot.headphones;
        if(h->state==APP_HEADPHONES_SCANNING) {
            const char *names[]={"Studio Headphones","Desk Audio","Travel Headset","Unavailable Headset"};
            h->count=sizeof(names)/sizeof(*names);
            for(unsigned i=0;i<h->count;++i) {
                h->devices[i].address[5]=(uint8_t)(i+1);
                snprintf(h->devices[i].name,sizeof(h->devices[i].name),"%s",names[i]);
            }
            h->state=APP_HEADPHONES_IDLE;
        } else if(fixture.headphones_fail) {
            h->state=APP_HEADPHONES_IDLE;h->error=-1;
        } else h->state=APP_HEADPHONES_CONNECTED;
        ++fixture.snapshot.revision;
    }
    *out=fixture.snapshot;
    return true;
}
static void applied(void *context, uint32_t revision, esp_gsp_err_t error)
{
    (void)context;
    const app_shell_snapshot_t *out=&fixture.snapshot;
    if (error!=ESP_GSP_OK || revision!=out->revision) {
        fprintf(stderr,"shell_sim: apply revision=%u current=%u error=%d\n",revision,out->revision,error);return;
    }
    if (fixture.video_pixels && !fixture.camera_case) {
        uint16_t canvas,visible;app_shell_video_bindings(&canvas,&visible);
        if (out->page==SHELL_WAITING && !fixture.video_shown) {
            if (esp_gsp_canvas_try_push(fixture.engine,canvas,fixture.video_pixels,960,NULL,NULL)!=ESP_GSP_OK
                    || esp_gsp_set_visible(fixture.engine,visible,true)!=ESP_GSP_OK) return;
            fixture.video_shown=true;
        } else if (out->page!=SHELL_WAITING && fixture.video_shown) {
            if (esp_gsp_set_visible(fixture.engine,visible,false)!=ESP_GSP_OK
                    || esp_gsp_canvas_stop(fixture.engine,canvas)!=ESP_GSP_OK) return;
            fixture.video_shown=false;
        }
    }
    /* Simulator-only observation. Tests still drive actual pointer input;
     * they never call the business callbacks or mutate bindings directly. */
    const char *path=getenv("MOSAICO_SIM_STATE_FILE");
    if (path && fixture.exported_revision!=out->revision) {
        size_t size=strlen(path)+5;
        char *temporary=malloc(size);
        if (!temporary) return;
        snprintf(temporary,size,"%s.tmp",path);
        FILE *file=fopen(temporary,"w");
        bool saved=false;
        if (file) {
            int written=fprintf(file,"{\"revision\":%u,\"page\":%d,\"error\":%d,\"app_count\":%u,\"app_offset\":%u,\"installed\":%s,\"erase_data\":%s,\"app_name\":\"%s\",\"wifi_on\":%s,\"wifi_state\":%u,\"configured\":%s,\"bt_on\":%s,\"bt_count\":%u,\"camera_filter\":%u,\"saved_count\":%u,\"reviewing\":%s,\"review_index\":%u,\"photo_count\":%u,\"front\":%s,\"brightness\":%u,\"headphone_state\":%u,\"headphone_count\":%u,\"headphone_offset\":%u,\"headphone_error\":%d,\"hotspot_active\":%s}\n",
                out->revision,out->page,out->error,out->app_count,out->app_offset,out->mirror_installed ? "true" : "false",out->erase_data ? "true" : "false",out->app_name,out->connections.wifi.enabled ? "true" : "false",out->connections.wifi.state,out->connections.wifi.configured ? "true" : "false",out->connections.bluetooth.enabled ? "true" : "false",out->connections.bluetooth.count,fixture.camera_view.filter,fixture.camera_view.saved_count,fixture.camera.reviewing ? "true" : "false",fixture.review_index,fixture.photo_count,fixture.front ? "true" : "false",out->brightness_percent,out->headphones.state,out->headphones.count,out->headphone_offset,out->headphones.error,out->connections.wifi.ap_active ? "true" : "false");
            int closed=fclose(file);
            if (written>0 && closed==0) saved=rename(temporary,path)==0;
        }
        if (!saved) remove(temporary);
        free(temporary);
        if (!saved) { fprintf(stderr,"shell_sim: could not save applied UI state\n"); return; }
        fixture.exported_revision=out->revision;
    }
}
esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    const char *mode=getenv("MOSAICO_SIM_CASE");
    bool installed=!mode || strcmp(mode,"empty")!=0;
    memset(&fixture.snapshot,0,sizeof(fixture.snapshot));
    fixture.snapshot.revision=1;fixture.snapshot.page=SHELL_HOME;
    fixture.snapshot.brightness_percent=100;
    fixture.snapshot.clock_minute=20*60+42;
    fixture.snapshot.battery_percent=83;
    fixture.snapshot.battery_charging=mode && !strcmp(mode,"battery-charging");
    fixture.snapshot.headphones.available=fixture.snapshot.headphones.ready=mode && !strcmp(mode,"headphones");
    fixture.snapshot.mirror_installed=installed;fixture.snapshot.app_count=installed ? 1 : 0;
    mosaico_wifi_snapshot_t *w=&fixture.snapshot.connections.wifi;
    w->enabled=true;w->state=MOSAICO_WIFI_IDLE;w->count=2;
    if(mode && !strcmp(mode,"status-bar"))w->state=MOSAICO_WIFI_IP_READY;
    strcpy(w->networks[0].ssid,"Studio");w->networks[0].secure=1;w->networks[0].rssi=-42;
    strcpy(w->networks[1].ssid,"Guest");w->networks[1].rssi=-60;
    mosaico_bt_snapshot_t *b=&fixture.snapshot.connections.bluetooth;
    b->available=b->enabled=b->advertising=true;b->count=1;
    if (mode && !strcmp(mode,"headphones")) fixture.snapshot.pairing_code_plus_one=123457;
    strcpy(b->name,"Mosaico-Shutter");strcpy(b->bonded[0],"A1:B2:C3:D4:E5:F6");
    strcpy(fixture.snapshot.app_name,installed ? "mirror" : "");
    if(installed)strcpy(fixture.snapshot.apps[0],"mirror");
    if (mode && !strcmp(mode,"catalog")) {
        fixture.snapshot.app_count=2;
        strcpy(fixture.snapshot.apps[0],"light_camera");strcpy(fixture.snapshot.apps[1],"mirror");
    }
    fixture.prefetch_stalls=mode && !strcmp(mode,"pagination-stalled");
    if(mode && (!strcmp(mode,"pagination") || !strcmp(mode,"pagination-many") || fixture.prefetch_stalls)) {
        fixture.snapshot.app_count=!strcmp(mode,"pagination-many") ? 20 : 8;
        pagination_fixture(0);
    }
    if(mode && !strcmp(mode,"grid")) {
        fixture.snapshot.app_count=6;
        for(unsigned i=0;i<6;++i)snprintf(fixture.snapshot.apps[i],49,"app_%u",i);
        strcpy(fixture.snapshot.apps[0],"light_camera");strcpy(fixture.snapshot.apps[1],"mirror");
        strcpy(fixture.snapshot.apps[2],"online_radio");strcpy(fixture.snapshot.apps[3],"voice_recorder");
    }
    fixture.fail_start=mode && strcmp(mode,"start-fail")==0;
    fixture.fail_stop=mode && strcmp(mode,"stop-fail")==0;
    fixture.engine=ui;
    fixture.camera_case=mode && !strcmp(mode,"camera");
    if (mode && (!strcmp(mode,"video") || fixture.camera_case)) {
        fixture.video_pixels=malloc(480*480*sizeof(uint16_t));
        if (!fixture.video_pixels) return ESP_GSP_ERR_NO_MEM;
        for (unsigned i=0;i<480*480;++i) fixture.video_pixels[i]=0x07e0;
        /* Immutable fixture source is retained until backend process exit:
         * deinit may run before final renderer/canvas teardown. */
    }
    app_shell_platform_t platform={.open_mirror=open_mirror,.select_app=select_app,.return_home=home,.manage=manage,.prefetch_catalog=prefetch_catalog,.connection_action=connections,.read=read_state,.time_ms=now,.applied=applied};
    return app_shell_create(ui,&platform,&fixture.ui);
}
void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    (void)ui;
    for(unsigned i=0;i<4;++i)free(fixture.saved_photos[i]);
    esp_gsp_err_t err=app_shell_destroy(&fixture.ui);
    fprintf(stderr,"shell_sim: cleanup=%d\n",err);
}
