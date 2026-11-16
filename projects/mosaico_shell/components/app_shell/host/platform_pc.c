#include "app_shell.h"
#include "gsp_sim_bridge.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* Explicit simulator fixture, not an installed mirror app or device Wi-Fi. */
static struct {
    app_shell_handle_t ui;
    app_shell_snapshot_t snapshot;
    uint64_t ready_at;
    shell_page_t destination;
    bool fail_start, fail_stop;
    uint32_t exported_revision;
    esp_gsp_handle_t engine;
    uint16_t *video_pixels;
    bool video_shown;
} fixture;
static uint64_t now(void *context) { (void)context; return gsp_sim_bridge_time_ms(); }
static bool open_mirror(void *context)
{
    (void)context;
    if (fixture.snapshot.page!=SHELL_HOME || !fixture.snapshot.mirror_installed) return false;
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
    for(unsigned i=0;i<SHELL_APPS_PER_PAGE;++i)if(!strcmp(id,fixture.snapshot.apps[i]))found=true;
    if(!found || fixture.snapshot.page!=SHELL_HOME)return false;
    strcpy(fixture.snapshot.app_name,id);
    if(edit) {fixture.snapshot.page=SHELL_MANAGE;++fixture.snapshot.revision;return true;}
    return open_mirror(context);
}
static bool manage(void *context,shell_manage_action_t action)
{
    (void)context;
    shell_page_t page=fixture.snapshot.page;
    if (action==SHELL_ADD_APP && page==SHELL_HOME) fixture.snapshot.page=SHELL_INSTALL;
    else if (action==SHELL_NEXT_APP && page==SHELL_HOME && fixture.snapshot.app_count>1)
        strcpy(fixture.snapshot.app_name,!strcmp(fixture.snapshot.app_name,"mirror") ? "another" : "mirror");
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
    case CONN_BACK:
        s->page=s->page==SHELL_SETTINGS ? SHELL_HOME :
            s->page==SHELL_WIFI_PASSWORD || s->page==SHELL_WIFI_FORGET ? SHELL_WIFI :
            s->page==SHELL_BT_FORGET ? SHELL_BT_DEVICE :
            s->page==SHELL_BT_DEVICE ? SHELL_BLUETOOTH : SHELL_SETTINGS;break;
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
    case CONN_BT_TOGGLE:b->enabled=!b->enabled;b->advertising=b->enabled;b->connected=false;break;
    case CONN_BT_ADVERTISE:b->enabled=true;b->advertising=true;break;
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
        ++fixture.snapshot.revision;
        fprintf(stderr,"shell_sim: page=%d error=%d\n",fixture.snapshot.page,fixture.snapshot.error);
    }
    *out=fixture.snapshot;
    return true;
}
static void applied(void *context, uint32_t revision, esp_gsp_err_t error)
{
    (void)context;
    const app_shell_snapshot_t *out=&fixture.snapshot;
    if (error!=ESP_GSP_OK || revision!=out->revision) return;
    if (fixture.video_pixels) {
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
            int written=fprintf(file,"{\"revision\":%u,\"page\":%d,\"error\":%d,\"app_count\":%u,\"installed\":%s,\"erase_data\":%s,\"app_name\":\"%s\",\"wifi_on\":%s,\"wifi_state\":%u,\"configured\":%s,\"bt_on\":%s,\"bt_count\":%u}\n",
                out->revision,out->page,out->error,out->app_count,out->mirror_installed ? "true" : "false",out->erase_data ? "true" : "false",out->app_name,out->connections.wifi.enabled ? "true" : "false",out->connections.wifi.state,out->connections.wifi.configured ? "true" : "false",out->connections.bluetooth.enabled ? "true" : "false",out->connections.bluetooth.count);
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
    fixture.snapshot.mirror_installed=installed;fixture.snapshot.app_count=installed ? 1 : 0;
    mosaico_wifi_snapshot_t *w=&fixture.snapshot.connections.wifi;
    w->enabled=true;w->state=MOSAICO_WIFI_IDLE;w->count=2;
    strcpy(w->networks[0].ssid,"Studio");w->networks[0].secure=1;w->networks[0].rssi=-42;
    strcpy(w->networks[1].ssid,"Guest");w->networks[1].rssi=-60;
    mosaico_bt_snapshot_t *b=&fixture.snapshot.connections.bluetooth;
    b->available=b->enabled=b->advertising=true;b->count=1;
    strcpy(b->name,"Mosaico-Shutter");strcpy(b->bonded[0],"A1:B2:C3:D4:E5:F6");
    strcpy(fixture.snapshot.app_name,installed ? "mirror" : "");
    if(installed)strcpy(fixture.snapshot.apps[0],"mirror");
    if (mode && !strcmp(mode,"catalog")) {
        fixture.snapshot.app_count=2;
        strcpy(fixture.snapshot.apps[0],"light_camera");strcpy(fixture.snapshot.apps[1],"mirror");
    }
    fixture.fail_start=mode && strcmp(mode,"start-fail")==0;
    fixture.fail_stop=mode && strcmp(mode,"stop-fail")==0;
    fixture.engine=ui;
    if (mode && strcmp(mode,"video")==0) {
        fixture.video_pixels=malloc(480*480*sizeof(uint16_t));
        if (!fixture.video_pixels) return ESP_GSP_ERR_NO_MEM;
        for (unsigned i=0;i<480*480;++i) fixture.video_pixels[i]=0x07e0;
        /* Immutable fixture source is retained until backend process exit:
         * deinit may run before final renderer/canvas teardown. */
    }
    app_shell_platform_t platform={.open_mirror=open_mirror,.select_app=select_app,.return_home=home,.manage=manage,.connection_action=connections,.read=read_state,.time_ms=now,.applied=applied};
    return app_shell_create(ui,&platform,&fixture.ui);
}
void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    (void)ui;
    esp_gsp_err_t err=app_shell_destroy(&fixture.ui);
    fprintf(stderr,"shell_sim: cleanup=%d\n",err);
}
