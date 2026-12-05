#include "app_desktop.h"
#include "app_display.h"
#include "app_shell.h"
#include "app_loader.h"
#include "app_runtime.h"
#include "app_transfer_rpc.h"
#include "app_store.h"
#include "app_storage.h"
#include "app_platform.h"
#include "app_orientation.h"
#include "app_connectivity.h"
#include "mosaico_hotspot.h"
#include "bsp/battery.h"
#ifdef CONFIG_BT_A2DP_ENABLE
#include "app_headphones.h"
#endif
#include "esp_gsp_esp_lcd.h"
#include "esp_log.h"
#include "esp_iris.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "iris_screen_mirror.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { COMMAND_OPEN, COMMAND_HOME, COMMAND_CATALOG_PAGE, COMMAND_SHOW_BLUETOOTH,
    COMMAND_MANAGE_BASE=10, COMMAND_CONNECTION_BASE=100 };
typedef struct { int command;unsigned app_offset;char argument[65]; } desktop_command_t;
enum { WORKER_STACK_BYTES=24576, COMMAND_QUEUE_LENGTH=4,
       DEFAULT_COMMAND_WAIT_MS=20, CAMERA_COMMAND_WAIT_MS=5,
       STATUS_CLOCK_POLL_MS=1000, STATUS_BATTERY_POLL_MS=5000,
       LOCAL_UTC_OFFSET_MINUTES=9*60, MIN_VALID_WALL_TIME=1704067200 };
typedef struct {
    esp_gsp_handle_t ui;
    app_shell_handle_t shell;
    esp_gsp_config_t config;
    esp_gsp_esp_lcd_config_t display;
    app_runtime_t *runtime;
    app_transfer_rpc_t *installer;
    app_store_record_t catalog_record;
    char catalog_ids[3][SHELL_APPS_PER_PAGE][49];
    unsigned catalog_offset;
    app_platform_t *platform;
    app_orientation_t *orientation;
    app_connectivity_t *connectivity;
    app_loader_system_context_t loader_services;
    mosaico_connection_snapshot_t connection_readback;
#ifdef CONFIG_BT_A2DP_ENABLE
    app_headphones_snapshot_t headphones_readback;
#endif
    QueueHandle_t commands;
    portMUX_TYPE lock;
    app_shell_snapshot_t snapshot;
    char app_id[49];
    char executable[192];
    uint32_t version;
    uint32_t reported_version,attempts;
    int last_result,platform_error;
    uint32_t phone_id;
    app_phone_action_t phone_action;
    app_phone_result_t phone_result;
    bool phone_dispatched;
    uint32_t phone_photo_count;
    int64_t phone_deadline;
    bool hotspot_releasing;
    bool hotspot_disabling;
    bool hotspot_return_home;
    shell_error_t hotspot_release_error;
    uint64_t clock_poll_at,battery_poll_at;
} desktop_t;
/* A single physical display and its runtime live until reboot. Private owner
 * pointer also retains partial startup if hardware callbacks have become live. */
static desktop_t *desktop;

static void publish(desktop_t *ctx, shell_page_t page, shell_error_t error)
{
    portENTER_CRITICAL(&ctx->lock);
    if (ctx->snapshot.page!=page || ctx->snapshot.error!=error) {
        ctx->snapshot.page=page; ctx->snapshot.error=error;
        ++ctx->snapshot.revision;
    }
    portEXIT_CRITICAL(&ctx->lock);
}
static bool submit(desktop_t *ctx, int command)
{
    desktop_command_t request={.command=command};
    return xQueueSend(ctx->commands,&request,0)==pdTRUE;
}
static bool connection_action(void *context,shell_connection_action_t action,const char *argument)
{
    desktop_t *ctx=context;
    if(!argument || strlen(argument)>64 || (unsigned)action>=CONN_ACTION_COUNT)return false;
    desktop_command_t request={.command=COMMAND_CONNECTION_BASE+(int)action};
    strcpy(request.argument,argument);
    bool result=xQueueSend(ctx->commands,&request,0)==pdTRUE;
    memset(request.argument,0,sizeof(request.argument));return result;
}
static bool open_mirror(void *context) { return submit(context,COMMAND_OPEN); }
static bool select_app(void *context,const char *id,bool edit)
{
    desktop_t *ctx=context;
    if (!id || !*id || strlen(id)>48) return false;
    desktop_command_t request={.command=edit ? COMMAND_MANAGE_BASE+SHELL_EDIT_APPS : COMMAND_OPEN};
    strcpy(request.argument,id);
    return xQueueSend(ctx->commands,&request,0)==pdTRUE;
}
static void app_action(void *context,uint32_t action)
{ desktop_t *ctx=context;app_platform_action(ctx->platform,action); }
static bool return_home(void *context) { return submit(context,COMMAND_HOME); }
static void touch_changed(void *context,bool pressed)
{
    desktop_t *ctx=context;app_orientation_touch(ctx->orientation,pressed);
}
static bool manage(void *context,shell_manage_action_t action)
{
    return submit(context,COMMAND_MANAGE_BASE+(int)action);
}
static bool prefetch_catalog(void *context,unsigned app_offset)
{
    desktop_t *ctx=context;
    desktop_command_t request={.command=COMMAND_CATALOG_PAGE,.app_offset=app_offset};
    return xQueueSend(ctx->commands,&request,0)==pdTRUE;
}
static void reload_catalog(desktop_t *ctx)
{
    unsigned count=0;
    int found=app_store_catalog(APP_STORAGE_ROOT,ctx->app_id,false,&ctx->catalog_record,&count);
    if (found==APP_STORE_OK) {
        strcpy(ctx->app_id,ctx->catalog_record.app_id);
        strcpy(ctx->executable,ctx->catalog_record.executable);
        ctx->version=ctx->catalog_record.version;
    } else { ctx->version=0;ctx->executable[0]=0; }
    unsigned last_offset=count ? ((count-1)/SHELL_APPS_PER_PAGE)*SHELL_APPS_PER_PAGE : 0;
    if (ctx->catalog_offset>last_offset) ctx->catalog_offset=last_offset;
    memset(ctx->catalog_ids,0,sizeof(ctx->catalog_ids));
    if (found==APP_STORE_OK) {
        unsigned enumerated=0;
        int result=app_store_catalog(APP_STORAGE_ROOT,"",false,&ctx->catalog_record,&enumerated);
        unsigned current=ctx->catalog_offset;
        for (unsigned i=0;result==APP_STORE_OK && i<count && i<current+2*SHELL_APPS_PER_PAGE;++i) {
            if (i+SHELL_APPS_PER_PAGE>=current) {
                unsigned relative=i+SHELL_APPS_PER_PAGE-current;
                strcpy(ctx->catalog_ids[relative/SHELL_APPS_PER_PAGE][relative%SHELL_APPS_PER_PAGE],
                       ctx->catalog_record.app_id);
            }
            if (i+1<count) {
                /* current may alias out: the catalog clears out before scanning. */
                char previous[49];strcpy(previous,ctx->catalog_record.app_id);
                result=app_store_catalog(APP_STORAGE_ROOT,previous,true,&ctx->catalog_record,&enumerated);
            }
        }
    }
    portENTER_CRITICAL(&ctx->lock);
    ctx->snapshot.mirror_installed=found==APP_STORE_OK;
    ctx->snapshot.app_count=count;
    strcpy(ctx->snapshot.app_name,found==APP_STORE_OK ? ctx->app_id : "");
    memcpy(ctx->snapshot.apps,ctx->catalog_ids[1],sizeof(ctx->snapshot.apps));
    memcpy(ctx->snapshot.adjacent_apps[0],ctx->catalog_ids[0],sizeof(ctx->snapshot.apps));
    memcpy(ctx->snapshot.adjacent_apps[1],ctx->catalog_ids[2],sizeof(ctx->snapshot.apps));
    ctx->snapshot.app_offset=ctx->catalog_offset;
    ctx->reported_version=ctx->version;
    ctx->snapshot.error=(found==APP_STORE_OK || found==APP_STORE_NOT_FOUND)
        ? SHELL_ERROR_NONE : SHELL_ERROR_START;
    ++ctx->snapshot.revision;
    portEXIT_CRITICAL(&ctx->lock);
}
static esp_gsp_err_t prepare_hub(void *context)
{
    desktop_t *ctx=context;return app_shell_hide_foreground(ctx->ui);
}
static bool read_snapshot(void *context, app_shell_snapshot_t *out)
{
    desktop_t *ctx=context;
    portENTER_CRITICAL(&ctx->lock);
    *out=ctx->snapshot;
    portEXIT_CRITICAL(&ctx->lock);
    return true;
}
static uint64_t clock_ms(void *context)
{
    (void)context;
    return (uint64_t)esp_timer_get_time()/1000;
}
static void record_result(desktop_t *ctx,int result)
{
    int platform_error=app_platform_last_error(ctx->platform);
    portENTER_CRITICAL(&ctx->lock);
    ctx->last_result=result;ctx->platform_error=platform_error;
    portEXIT_CRITICAL(&ctx->lock);
}
static void put32(uint8_t *p,uint32_t value)
{
    for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(value>>(8*i));
}
static esp_err_t control_rpc(const esp_iris_rpc_request_t *request,uint8_t *response,
                            size_t capacity,size_t *size,void *context)
{
    desktop_t *ctx=context;
    if(!request->payload || !request->payload_size || request->payload_size>49 || capacity<4 || !size)
        return ESP_ERR_INVALID_ARG;
    if(request->payload_size>1) {
        if(request->payload[0]!=1)return ESP_ERR_INVALID_ARG;
        char id[49]={0};size_t length=request->payload_size-1;
        for(size_t i=0;i<length;++i) {
            char c=(char)request->payload[i+1];
            if((i==0 && (c<'a' || c>'z')) || !((c>='a' && c<='z') || (c>='0' && c<='9') || c=='_'))
                return ESP_ERR_INVALID_ARG;
            id[i]=c;
        }
        if(!select_app(ctx,id,false))return ESP_ERR_INVALID_STATE;
        memcpy(response,"DPA1",4);*size=4;return ESP_OK;
    }
    int command;
    if(request->payload[0]==1) command=COMMAND_OPEN;
    else if(request->payload[0]==2) command=COMMAND_HOME;
    else if(request->payload[0]==3) command=COMMAND_SHOW_BLUETOOTH;
    else return ESP_ERR_INVALID_ARG;
    if(!submit(ctx,command))return ESP_ERR_INVALID_STATE;
    memcpy(response,"DPA1",4);*size=4;return ESP_OK;
}
static esp_err_t status_rpc(const esp_iris_rpc_request_t *request,uint8_t *response,
                           size_t capacity,size_t *size,void *context)
{
    desktop_t *ctx=context;
    if(!size)return ESP_ERR_INVALID_ARG;
    if(request->payload_size==1 && request->payload[0]==1) {
        if(capacity<128)return ESP_ERR_INVALID_ARG;
        memset(response,0,128);memcpy(response,"CON1",4);
        portENTER_CRITICAL(&ctx->lock);
        const mosaico_connection_snapshot_t *c=&ctx->snapshot.connections;
        const mosaico_wifi_snapshot_t *w=&c->wifi;
        const mosaico_bt_snapshot_t *b=&c->bluetooth;
        uint32_t flags=(w->enabled?1:0)|(w->ap_active?2:0)|(w->scanning?4:0)|
            (b->available?8:0)|(b->enabled?16:0)|(b->connected?32:0)|(b->encrypted?64:0)|
            (b->pending?128:0)|(w->configured?256:0)|(w->suspended?512:0)|(b->advertising?1024:0);
        put32(response+4,w->revision);put32(response+8,w->state);put32(response+12,flags);
        put32(response+16,(uint32_t)w->error);put32(response+20,(uint32_t)b->error);
        memcpy(response+24,w->ssid,33);memcpy(response+57,w->ip,16);
        memcpy(response+73,b->name,32);memcpy(response+105,b->peer,18);
        response[123]=b->count;response[124]=w->count;
        portEXIT_CRITICAL(&ctx->lock);
        app_connectivity_bt_pairing_status(response+125);
        *size=128;return ESP_OK;
    }
    if(request->payload_size==1 && request->payload[0]==2) {
        if(capacity<16)return ESP_ERR_INVALID_ARG;
        uint32_t button[3];
        app_platform_boot_button_status(ctx->platform,button);
        memcpy(response,"KEY1",4);
        for(unsigned i=0;i<3;++i)put32(response+4+4*i,button[i]);
        *size=16;return ESP_OK;
    }
    if(request->payload_size || capacity<36) return ESP_ERR_INVALID_ARG;
    uint32_t free_internal=(uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    memcpy(response,"DPS1",4);
    portENTER_CRITICAL(&ctx->lock);
    put32(response+4,ctx->snapshot.page);put32(response+8,ctx->snapshot.error);
    put32(response+12,(uint32_t)ctx->last_result);put32(response+16,ctx->snapshot.mirror_installed);
    put32(response+20,ctx->reported_version);put32(response+24,free_internal);
    put32(response+28,(uint32_t)ctx->platform_error);put32(response+32,ctx->attempts);
    portEXIT_CRITICAL(&ctx->lock);
    *size=36;return ESP_OK;
}
static esp_err_t orientation_rpc(const esp_iris_rpc_request_t *request,uint8_t *response,
                                size_t capacity,size_t *size,void *context)
{
    desktop_t *ctx=context;
    if (request->payload_size || capacity<32 || !size) return ESP_ERR_INVALID_ARG;
    app_orientation_status_t state;
    app_orientation_status(ctx->orientation,&state);
    memcpy(response,"ORI1",4);put32(response+4,state.enabled);
    put32(response+8,state.degrees);put32(response+12,state.target);
    put32(response+16,(uint32_t)state.error);
    memcpy(response+20,&state.x_g,4);memcpy(response+24,&state.y_g,4);memcpy(response+28,&state.z_g,4);
    *size=32;return ESP_OK;
}
static void refresh_connections(desktop_t *ctx)
{
    app_connectivity_snapshot(ctx->connectivity,&ctx->connection_readback);
    uint32_t pairing_code=app_connectivity_pairing_code_plus_one(ctx->connectivity);
#ifdef CONFIG_BT_A2DP_ENABLE
    app_headphones_snapshot(&ctx->headphones_readback);
#endif
    portENTER_CRITICAL(&ctx->lock);
    if(ctx->snapshot.pairing_code_plus_one!=pairing_code) {
        ctx->snapshot.pairing_code_plus_one=pairing_code;
        ++ctx->snapshot.revision;
    }
    if(memcmp(&ctx->snapshot.connections,&ctx->connection_readback,sizeof(ctx->connection_readback))) {
        ctx->snapshot.connections=ctx->connection_readback;++ctx->snapshot.revision;
        if(ctx->snapshot.wifi_offset>=ctx->snapshot.connections.wifi.count)ctx->snapshot.wifi_offset=0;
    }
#ifdef CONFIG_BT_A2DP_ENABLE
    if(memcmp(&ctx->snapshot.headphones,&ctx->headphones_readback,sizeof(ctx->headphones_readback))) {
        ctx->snapshot.headphones=ctx->headphones_readback;
        if(ctx->snapshot.headphone_offset>=ctx->snapshot.headphones.count)ctx->snapshot.headphone_offset=0;
        ++ctx->snapshot.revision;
    }
#endif
    portEXIT_CRITICAL(&ctx->lock);
}
static void refresh_status_bar(desktop_t *ctx,uint64_t now_ms)
{
    if(ctx->snapshot.page!=SHELL_HOME && ctx->snapshot.page<SHELL_SETTINGS)return;
    if(now_ms<ctx->clock_poll_at && now_ms<ctx->battery_poll_at)return;
    int16_t minute=ctx->snapshot.clock_minute;
    int8_t battery=ctx->snapshot.battery_percent;
    bool charging=ctx->snapshot.battery_charging;
    if(now_ms>=ctx->clock_poll_at) {
        ctx->clock_poll_at=now_ms+STATUS_CLOCK_POLL_MS;
        time_t now=time(NULL);
        minute=now>=MIN_VALID_WALL_TIME ? (int16_t)((now/60+LOCAL_UTC_OFFSET_MINUTES)%(24*60)) : -1;
    }
    if(now_ms>=ctx->battery_poll_at) {
        ctx->battery_poll_at=now_ms+STATUS_BATTERY_POLL_MS;
        bsp_battery_status_t status={0};
        battery=bsp_battery_init()==ESP_OK && bsp_battery_read(&status)==ESP_OK
            && status.voltage_mv>0 && status.state_of_charge<=100 ? (int8_t)status.state_of_charge : -1;
        charging=battery>=0 && status.average_current_ma>0;
    }
    portENTER_CRITICAL(&ctx->lock);
    if(minute!=ctx->snapshot.clock_minute || battery!=ctx->snapshot.battery_percent ||
            charging!=ctx->snapshot.battery_charging) {
        ctx->snapshot.clock_minute=minute;
        ctx->snapshot.battery_percent=battery;
        ctx->snapshot.battery_charging=charging;
        ++ctx->snapshot.revision;
    }
    portEXIT_CRITICAL(&ctx->lock);
}
static void handle_connection(desktop_t *ctx,shell_connection_action_t action,const char *argument)
{
    if(app_runtime_state(ctx->runtime)!=APP_RUNTIME_HOME || app_transfer_rpc_busy(ctx->installer))return;
    shell_page_t page=ctx->snapshot.page,next=page;esp_err_t result=ESP_OK;
    const mosaico_wifi_snapshot_t *w=&ctx->snapshot.connections.wifi;
    if(action==CONN_SETTINGS && page==SHELL_HOME)next=SHELL_SETTINGS;
    else if(action==CONN_WIFI && page==SHELL_SETTINGS) {
        next=SHELL_WIFI;
        if(w->enabled && !w->scanning)result=app_connectivity_scan(ctx->connectivity);
    } else if(action==CONN_BLUETOOTH && page==SHELL_SETTINGS)next=SHELL_BLUETOOTH;
    else if(page==SHELL_SETTINGS && action==CONN_BRIGHTNESS_SET) {
        char *end;
        unsigned long value=strtoul(argument,&end,10);
        if(*end || value<10 || value>100)result=ESP_ERR_INVALID_ARG;
        else if(value!=app_display_brightness_get() || ctx->snapshot.error!=SHELL_ERROR_NONE)
            result=app_display_brightness_set((unsigned)value);
        portENTER_CRITICAL(&ctx->lock);
        ctx->snapshot.brightness_percent=app_display_brightness_get();
        ++ctx->snapshot.revision;portEXIT_CRITICAL(&ctx->lock);
    }
    else if(action==CONN_BACK) {
        if(page==SHELL_WIFI_PASSWORD || page==SHELL_WIFI_FORGET)next=SHELL_WIFI;
        else if(page==SHELL_BT_FORGET)next=SHELL_BT_DEVICE;
        else if(page==SHELL_BT_DEVICE || page==SHELL_HEADPHONES)next=SHELL_BLUETOOTH;
        else if(page==SHELL_WIFI || page==SHELL_BLUETOOTH)next=SHELL_SETTINGS;
        else if(page==SHELL_SETTINGS)next=SHELL_HOME;
    } else if(page==SHELL_WIFI) {
        if(action==CONN_WIFI_TOGGLE)result=app_connectivity_wifi_enabled(ctx->connectivity,!w->enabled);
        else if(action==CONN_WIFI_SCAN)result=app_connectivity_scan(ctx->connectivity);
        else if(action==CONN_WIFI_DISCONNECT)result=app_connectivity_disconnect(ctx->connectivity);
        else if(action==CONN_WIFI_FORGET_PROMPT && w->configured)next=SHELL_WIFI_FORGET;
        else if(action==CONN_WIFI_NEXT) {
            portENTER_CRITICAL(&ctx->lock);
            ctx->snapshot.wifi_offset=ctx->snapshot.wifi_offset+4<w->count ? ctx->snapshot.wifi_offset+4 : 0;
            ++ctx->snapshot.revision;portEXIT_CRITICAL(&ctx->lock);
        } else if(action==CONN_WIFI_SELECT && w->enabled && !w->scanning) {
            bool found=false,secure=false;
            for(unsigned i=0;i<w->count;++i)if(!strcmp(w->networks[i].ssid,argument)) {
                found=true;secure=w->networks[i].secure;break;
            }
            if(found) {
                portENTER_CRITICAL(&ctx->lock);strcpy(ctx->snapshot.selected_ssid,argument);
                ++ctx->snapshot.revision;portEXIT_CRITICAL(&ctx->lock);
                if(secure)next=SHELL_WIFI_PASSWORD;
                else result=app_connectivity_join(ctx->connectivity,argument,"");
            }
        }
    } else if(page==SHELL_WIFI_PASSWORD && action==CONN_WIFI_JOIN) {
        result=app_connectivity_join(ctx->connectivity,ctx->snapshot.selected_ssid,argument);
        if(result==ESP_OK)next=SHELL_WIFI;
    } else if(page==SHELL_WIFI_FORGET && action==CONN_WIFI_FORGET_CONFIRM) {
        result=app_connectivity_forget(ctx->connectivity);if(result==ESP_OK)next=SHELL_WIFI;
#ifdef CONFIG_BT_A2DP_ENABLE
    } else if(page==SHELL_BLUETOOTH && action==CONN_HEADPHONES) {
        next=SHELL_HEADPHONES;
        result=app_headphones_start();
    } else if(page==SHELL_HEADPHONES) {
        if(action==CONN_HEADPHONE_SCAN)result=app_headphones_scan();
        else if(action==CONN_HEADPHONE_CONNECT)result=app_headphones_connect(argument);
        else if(action==CONN_HEADPHONE_DISCONNECT)result=app_headphones_disconnect();
        else if(action==CONN_HEADPHONE_NEXT) {
            portENTER_CRITICAL(&ctx->lock);
            unsigned next_offset=ctx->snapshot.headphone_offset+SHELL_HEADPHONES_PER_PAGE;
            ctx->snapshot.headphone_offset=next_offset<ctx->snapshot.headphones.count ? next_offset : 0;
            ++ctx->snapshot.revision;
            portEXIT_CRITICAL(&ctx->lock);
        }
#endif
    } else if(page==SHELL_BLUETOOTH) {
        if(action==CONN_BT_TOGGLE)result=app_connectivity_bt_enabled(ctx->connectivity,!ctx->snapshot.connections.bluetooth.enabled);
        else if(action==CONN_BT_ADVERTISE) {
            if(argument[0]) result=app_connectivity_bt_confirm((uint32_t)strtoul(argument,NULL,10));
            else result=app_connectivity_bt_enabled(ctx->connectivity,true);
        }
        else if(action==CONN_BT_SELECT && strlen(argument)==17) {
            portENTER_CRITICAL(&ctx->lock);strcpy(ctx->snapshot.selected_peer,argument);
            ++ctx->snapshot.revision;portEXIT_CRITICAL(&ctx->lock);next=SHELL_BT_DEVICE;
        }
    } else if(page==SHELL_BT_DEVICE) {
        if(action==CONN_BT_DISCONNECT) {
            if(!strcmp(ctx->snapshot.selected_peer,ctx->snapshot.connections.bluetooth.peer))
                result=app_connectivity_bt_disconnect(ctx->connectivity);
        } else if(action==CONN_BT_FORGET_PROMPT)next=SHELL_BT_FORGET;
    } else if(page==SHELL_BT_FORGET && action==CONN_BT_FORGET_CONFIRM) {
        result=app_connectivity_bt_forget(ctx->connectivity,ctx->snapshot.selected_peer);
        if(result==ESP_OK)next=SHELL_BLUETOOTH;
    }
    refresh_connections(ctx);
    publish(ctx,next,result==ESP_OK ? SHELL_ERROR_NONE : SHELL_ERROR_MANAGE);
}
static void close_home_hotspot(desktop_t *ctx,shell_error_t error,bool return_home)
{
    int result=app_platform_home_hotspot_close(ctx->platform);
    if (result==MOSAICO_OK && ctx->hotspot_disabling &&
        app_connectivity_ap_release(ctx->connectivity)!=ESP_OK) result=MOSAICO_BUSY;
    ctx->hotspot_releasing=result!=MOSAICO_OK;
    ctx->hotspot_release_error=error;
    ctx->hotspot_return_home=return_home;
    refresh_connections(ctx);
    if (ctx->hotspot_releasing) {
        shell_page_t pending=ctx->snapshot.page==SHELL_HOTSPOT ? SHELL_HOTSPOT : SHELL_STOPPING;
        publish(ctx,pending,result==MOSAICO_BUSY ? error : SHELL_ERROR_MANAGE);
        return;
    }
    ctx->hotspot_disabling=false;
    portENTER_CRITICAL(&ctx->lock);
    if(!ctx->snapshot.connections.wifi.ap_active)
        memset(ctx->snapshot.hotspot_password,0,sizeof(ctx->snapshot.hotspot_password));
    ++ctx->snapshot.revision;
    portEXIT_CRITICAL(&ctx->lock);
    publish(ctx,return_home ? SHELL_HOME : SHELL_HOTSPOT,error);
}
static void finish_app_close(desktop_t *ctx,shell_error_t error)
{
    if (!strcmp(ctx->app_id,"mirror") && app_connectivity_ap_active(ctx->connectivity)) {
        ctx->hotspot_disabling=true;
        close_home_hotspot(ctx,error,true);
    } else {
        publish(ctx,SHELL_HOME,error);
    }
}
static void toggle_home_hotspot(desktop_t *ctx)
{
    shell_page_t page=ctx->snapshot.page;
    if (ctx->hotspot_releasing || (page!=SHELL_HOME && page!=SHELL_HOTSPOT)) return;
    bool enabled=ctx->snapshot.connections.wifi.ap_active;
    if (page==SHELL_HOME) {
        publish(ctx,SHELL_HOTSPOT,SHELL_ERROR_NONE);
        return;
    }
    if (enabled) {
        ctx->hotspot_disabling=true;
        close_home_hotspot(ctx,SHELL_ERROR_NONE,false);
        return;
    }
    char password[sizeof(ctx->snapshot.hotspot_password)]={0};
    if (app_connectivity_ap_acquire(ctx->connectivity)!=ESP_OK ||
        app_platform_home_hotspot_open(ctx->platform,password,sizeof(password))!=MOSAICO_OK) {
        ctx->hotspot_disabling=true;
        close_home_hotspot(ctx,SHELL_ERROR_HOTSPOT,false);
        return;
    }
    portENTER_CRITICAL(&ctx->lock);
    memcpy(ctx->snapshot.hotspot_password,password,sizeof(password));
    ++ctx->snapshot.revision;
    portEXIT_CRITICAL(&ctx->lock);
    refresh_connections(ctx);
    publish(ctx,SHELL_HOTSPOT,SHELL_ERROR_NONE);
}
static bool select_current(desktop_t *ctx,const char *id)
{
    int result=app_store_read_active(APP_STORAGE_ROOT,id,&ctx->catalog_record);
    if(result!=APP_STORE_OK){record_result(ctx,result);reload_catalog(ctx);return false;}
    strcpy(ctx->app_id,ctx->catalog_record.app_id);
    strcpy(ctx->executable,ctx->catalog_record.executable);ctx->version=ctx->catalog_record.version;
    portENTER_CRITICAL(&ctx->lock);
    strcpy(ctx->snapshot.app_name,ctx->app_id);ctx->reported_version=ctx->version;
    ++ctx->snapshot.revision;portEXIT_CRITICAL(&ctx->lock);
    return true;
}
static bool open_current(desktop_t *ctx)
{
    if (!strcmp(ctx->app_id,"mirror")) {
        if (!app_connectivity_ap_active(ctx->connectivity)) {
            publish(ctx,SHELL_OPENING,SHELL_ERROR_NONE);
            esp_err_t result=app_connectivity_ap_acquire(ctx->connectivity);
            refresh_connections(ctx);
            if (result!=ESP_OK) {
                publish(ctx,SHELL_HOME,SHELL_ERROR_HOTSPOT);
                return false;
            }
            portENTER_CRITICAL(&ctx->lock);
            strcpy(ctx->snapshot.hotspot_password,app_connectivity_ap_password(ctx->connectivity));
            portEXIT_CRITICAL(&ctx->lock);
        }
        if (app_display_blank_set(APP_DISPLAY_BLANK_BUTTON,false)!=ESP_OK) {
            finish_app_close(ctx,SHELL_ERROR_START);
            return false;
        }
    }
    portENTER_CRITICAL(&ctx->lock);++ctx->attempts;portEXIT_CRITICAL(&ctx->lock);
    app_platform_reset_error(ctx->platform);
    ESP_LOGI("desktop","Opening id=%s version=%lu path=%s",ctx->app_id,(unsigned long)ctx->version,ctx->executable);
    int result=MOSAICO_ERROR;
    if(ctx->version) {
        publish(ctx,SHELL_OPENING,SHELL_ERROR_NONE);
        if(app_platform_select(ctx->platform,ctx->app_id)==ESP_OK)
            result=app_runtime_open(ctx->runtime,ctx->executable,ctx->app_id,ctx->version);
    }
    record_result(ctx,result);
    ESP_LOGI("desktop","App start result=%d platform_error=0x%x",result,(unsigned)ctx->platform_error);
    if(result==MOSAICO_OK)publish(ctx,SHELL_WAITING,SHELL_ERROR_NONE);
    else if(app_runtime_state(ctx->runtime)==APP_RUNTIME_STOPPING)publish(ctx,SHELL_STOPPING,SHELL_ERROR_STOP);
    else finish_app_close(ctx,SHELL_ERROR_START);
    return result==MOSAICO_OK;
}
static bool phone_submit(void *owner,app_phone_action_t action,uint32_t *id)
{
    desktop_t *ctx=owner;
    portENTER_CRITICAL(&ctx->lock);
    bool available=!ctx->phone_action;
    if(available) {
        if(++ctx->phone_id==0)++ctx->phone_id;
        *id=ctx->phone_id;
        ctx->phone_action=action;ctx->phone_result=PHONE_PENDING;
    }
    portEXIT_CRITICAL(&ctx->lock);
    return available;
}
static app_phone_result_t phone_result(void *owner,uint32_t id)
{
    desktop_t *ctx=owner;
    portENTER_CRITICAL(&ctx->lock);
    app_phone_result_t result=id==ctx->phone_id ? ctx->phone_result : PHONE_FAILED;
    portEXIT_CRITICAL(&ctx->lock);
    return result;
}
static app_phone_result_t perform_phone(desktop_t *ctx,app_phone_action_t action)
{
    static const char *const apps[]={
        [PHONE_MIRROR]="mirror",[PHONE_MIRROR_STOP]="mirror",[PHONE_PHOTO]="light_camera",
        [PHONE_RECORD]="voice_recorder",[PHONE_RECORD_STOP]="voice_recorder",
        [PHONE_RADIO]="online_radio",[PHONE_RADIO_STOP]="online_radio",
    };
    const char *id=apps[action];
    bool stop=action==PHONE_MIRROR_STOP || action==PHONE_RECORD_STOP || action==PHONE_RADIO_STOP;
    app_runtime_state_t state=app_runtime_state(ctx->runtime);
    if(state==APP_RUNTIME_STOPPING ||
            (ctx->hotspot_releasing && ctx->snapshot.page==SHELL_STOPPING))return PHONE_PENDING;
    if(app_transfer_rpc_busy(ctx->installer))return PHONE_BUSY;
    if(state==APP_RUNTIME_ACTIVE) {
        bool same=!strcmp(ctx->app_id,id);
        if(same && action!=PHONE_MIRROR_STOP) {
            if(app_platform_phone_action(ctx->platform,action))return PHONE_DONE;
            if(action!=PHONE_PHOTO)return PHONE_FAILED;
        }
        if(stop && !same)return PHONE_DONE;
        if(app_platform_capture_active(ctx->platform))return PHONE_BUSY;
        int closed=app_runtime_close(ctx->runtime);
        if(closed==MOSAICO_BUSY){publish(ctx,SHELL_STOPPING,SHELL_ERROR_NONE);return PHONE_PENDING;}
        if(closed!=MOSAICO_OK){publish(ctx,SHELL_STOPPING,SHELL_ERROR_STOP);return PHONE_FAILED;}
        finish_app_close(ctx,SHELL_ERROR_NONE);
        if(ctx->hotspot_releasing)return PHONE_PENDING;
    }
    if(stop)return PHONE_DONE;
    if(ctx->snapshot.page==SHELL_HOTSPOT) {
        close_home_hotspot(ctx,SHELL_ERROR_NONE,true);
        if(ctx->snapshot.page==SHELL_HOTSPOT)return PHONE_PENDING;
    }
    if(ctx->snapshot.page!=SHELL_HOME)return PHONE_BUSY;
    if(!select_current(ctx,id) || !open_current(ctx))return PHONE_FAILED;
    return app_platform_phone_action(ctx->platform,action) ? PHONE_DONE : PHONE_FAILED;
}
static void poll_phone(desktop_t *ctx)
{
    portENTER_CRITICAL(&ctx->lock);
    app_phone_action_t action=ctx->phone_action;
    portEXIT_CRITICAL(&ctx->lock);
    if(!action)return;
    if(!ctx->phone_deadline) {
        ctx->phone_deadline=esp_timer_get_time()+5000000;
        ctx->phone_photo_count=app_platform_photo_count(ctx->platform);
    }
    app_phone_result_t result=PHONE_FAILED;
    if(esp_timer_get_time()<ctx->phone_deadline) {
        if(!ctx->phone_dispatched) {
            result=perform_phone(ctx,action);
            ctx->phone_dispatched=result==PHONE_DONE;
        }
        if(ctx->phone_dispatched)result=app_platform_phone_completed(ctx->platform,action,ctx->phone_photo_count)
            ? PHONE_DONE : PHONE_PENDING;
    }
    if(result==PHONE_PENDING)return;
    ctx->phone_deadline=0;ctx->phone_dispatched=false;
    portENTER_CRITICAL(&ctx->lock);
    ctx->phone_action=0;ctx->phone_result=result;
    portEXIT_CRITICAL(&ctx->lock);
}
static unsigned command_wait_ms(const char *id,shell_page_t page)
{
    return page==SHELL_WAITING && !strcmp(id,"light_camera") ? CAMERA_COMMAND_WAIT_MS : DEFAULT_COMMAND_WAIT_MS;
}
static void worker(void *context)
{
    desktop_t *ctx=context;
    uint32_t visible_pairing_code=0;
    uint64_t pairing_visible_since=0;
    for (;;) {
#ifdef CONFIG_BT_A2DP_ENABLE
        app_headphones_flush_devices();
#endif
        uint64_t now_ms=(uint64_t)esp_timer_get_time()/1000;
        bool mirroring=app_runtime_state(ctx->runtime)!=APP_RUNTIME_HOME && !strcmp(ctx->app_id,"mirror");
        app_platform_poll_screen(ctx->platform,mirroring);
        app_connectivity_poll(ctx->connectivity,now_ms);refresh_connections(ctx);
        if (app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME) {
            uint32_t code=ctx->snapshot.page==SHELL_BLUETOOTH ? ctx->snapshot.pairing_code_plus_one : 0;
            if(code!=visible_pairing_code) {
                visible_pairing_code=code;
                pairing_visible_since=now_ms;
            }
            if(app_platform_take_boot_click(ctx->platform) && code && now_ms-pairing_visible_since>=750) {
                app_connectivity_bt_confirm(code);
                refresh_connections(ctx);
            }
        } else {
            visible_pairing_code=0;
        }
        refresh_status_bar(ctx,now_ms);
        app_orientation_poll(ctx->orientation,now_ms);
        if (ctx->hotspot_releasing) close_home_hotspot(ctx,ctx->hotspot_release_error,ctx->hotspot_return_home);
        if (app_transfer_rpc_poll(ctx->installer,app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME
                && (ctx->snapshot.page==SHELL_HOME || ctx->snapshot.page==SHELL_INSTALL))) {
            reload_catalog(ctx);
            if (ctx->snapshot.page==SHELL_INSTALL) publish(ctx,SHELL_HOME,SHELL_ERROR_NONE);
        }
        poll_phone(ctx);
        desktop_command_t request;
        if (xQueueReceive(ctx->commands,&request,pdMS_TO_TICKS(command_wait_ms(ctx->app_id,ctx->snapshot.page)))==pdTRUE) {
            int command=request.command;
            if ((command==COMMAND_OPEN || command==COMMAND_MANAGE_BASE+SHELL_EDIT_APPS) && request.argument[0]) {
                if (ctx->snapshot.page!=SHELL_HOME || app_runtime_state(ctx->runtime)!=APP_RUNTIME_HOME
                        || app_transfer_rpc_busy(ctx->installer))continue;
                if(!select_current(ctx,request.argument))continue;
            }
            if (command==COMMAND_CATALOG_PAGE) {
                if (ctx->snapshot.page==SHELL_HOME && app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME
                        && !app_transfer_rpc_busy(ctx->installer) && request.app_offset!=ctx->catalog_offset) {
                    ctx->catalog_offset=request.app_offset;
                    reload_catalog(ctx);
                }
            } else if (command==COMMAND_SHOW_BLUETOOTH && app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME) {
                if (!app_transfer_rpc_busy(ctx->installer) &&
                    (ctx->snapshot.page==SHELL_HOME || ctx->snapshot.page==SHELL_SETTINGS))
                    publish(ctx,SHELL_BLUETOOTH,SHELL_ERROR_NONE);
            } else if(command>=COMMAND_CONNECTION_BASE) {
                handle_connection(ctx,(shell_connection_action_t)(command-COMMAND_CONNECTION_BASE),request.argument);
                memset(request.argument,0,sizeof(request.argument));
            } else if (command>=COMMAND_MANAGE_BASE && app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME) {
                if (app_transfer_rpc_busy(ctx->installer)) {
                    publish(ctx,ctx->snapshot.page,SHELL_ERROR_MANAGE);continue;
                }
                int action=command-COMMAND_MANAGE_BASE;
                shell_page_t page=ctx->snapshot.page;
                if (action==SHELL_HOTSPOT_TOGGLE) toggle_home_hotspot(ctx);
                else if (action==SHELL_ADD_APP && page==SHELL_HOME) publish(ctx,SHELL_INSTALL,SHELL_ERROR_NONE);
                else if (action==SHELL_EDIT_APPS && page==SHELL_HOME && ctx->version)
                    publish(ctx,SHELL_MANAGE,SHELL_ERROR_NONE);
                else if (action==SHELL_DELETE_PROMPT && page==SHELL_MANAGE) {
                    portENTER_CRITICAL(&ctx->lock);ctx->snapshot.erase_data=false;portEXIT_CRITICAL(&ctx->lock);
                    publish(ctx,SHELL_DELETE,SHELL_ERROR_NONE);
                } else if (action==SHELL_TOGGLE_DATA && page==SHELL_DELETE) {
                    portENTER_CRITICAL(&ctx->lock);
                    ctx->snapshot.erase_data=!ctx->snapshot.erase_data;++ctx->snapshot.revision;
                    portEXIT_CRITICAL(&ctx->lock);
                } else if (action==SHELL_DELETE_CONFIRM && page==SHELL_DELETE) {
                    publish(ctx,SHELL_DELETING,SHELL_ERROR_NONE);
                    int result=app_store_uninstall(APP_STORAGE_ROOT,ctx->app_id,ctx->snapshot.erase_data);
                    /* Retain the confirmed target on failure. A catalog reload
                     * could otherwise select its sibling and a retry delete the
                     * wrong app. Leaving this dialog refreshes the live catalog. */
                    if (result==APP_STORE_OK) reload_catalog(ctx);
                    record_result(ctx,result);
                    ESP_LOGI("desktop","Uninstall mirror result=%d",result);
                    publish(ctx,result==APP_STORE_OK ? SHELL_HOME : SHELL_DELETE,
                        result==APP_STORE_OK ? SHELL_ERROR_NONE : SHELL_ERROR_MANAGE);
                }
            } else if (command==COMMAND_HOME && app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME) {
                if (ctx->hotspot_releasing && ctx->snapshot.page==SHELL_STOPPING) continue;
                if (ctx->snapshot.page==SHELL_HOTSPOT) { close_home_hotspot(ctx,SHELL_ERROR_NONE,true);continue; }
                reload_catalog(ctx);
                publish(ctx,SHELL_HOME,SHELL_ERROR_NONE);
            } else if (command==COMMAND_OPEN && ctx->snapshot.page==SHELL_HOME && app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME) {
                if (app_transfer_rpc_busy(ctx->installer)) continue;
                (void)open_current(ctx);
            } else if (command==COMMAND_HOME && app_runtime_state(ctx->runtime)!=APP_RUNTIME_HOME) {
                publish(ctx,SHELL_STOPPING,SHELL_ERROR_NONE);
                int result=app_runtime_close(ctx->runtime);
                record_result(ctx,result);
                if (result==MOSAICO_OK) finish_app_close(ctx,SHELL_ERROR_NONE);
                else if (result!=MOSAICO_BUSY) publish(ctx,SHELL_STOPPING,SHELL_ERROR_STOP);
            }
        }
        if (app_runtime_state(ctx->runtime)!=APP_RUNTIME_HOME) {
            int result=app_runtime_poll(ctx->runtime);
            record_result(ctx,result);
            if (app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME)
                finish_app_close(ctx,result==MOSAICO_OK ? SHELL_ERROR_NONE : SHELL_ERROR_RUNTIME);
            else if (app_runtime_state(ctx->runtime)==APP_RUNTIME_STOPPING && result!=MOSAICO_BUSY)
                publish(ctx,SHELL_STOPPING,SHELL_ERROR_STOP);
        }
    }
}

esp_err_t app_desktop_start(const app_desktop_mirror_t *mirror, bool catalog_invalid)
{
    if (desktop) return ESP_ERR_INVALID_STATE;
    if (mirror && (!mirror->app_id || !mirror->executable || !mirror->version
            || strlen(mirror->app_id)>48 || !*mirror->app_id
            || strlen(mirror->executable)>191 || !*mirror->executable)) return ESP_ERR_INVALID_ARG;
    desktop_t *ctx=calloc(1,sizeof(*ctx));
    if (!ctx) return ESP_ERR_NO_MEM;
    ctx->lock=(portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    ctx->commands=xQueueCreate(COMMAND_QUEUE_LENGTH,sizeof(desktop_command_t));
    if (!ctx->commands) {
        if (ctx->runtime) app_runtime_destroy(ctx->runtime);
        if (ctx->commands) vQueueDelete(ctx->commands);
        free(ctx); return ESP_ERR_NO_MEM;
    }
    ctx->snapshot.revision=1;ctx->snapshot.page=SHELL_HOME;
    ctx->snapshot.clock_minute=-1;ctx->snapshot.battery_percent=-1;
    ctx->snapshot.error=catalog_invalid ? SHELL_ERROR_START : SHELL_ERROR_NONE;
    ctx->snapshot.mirror_installed=mirror!=NULL;ctx->snapshot.app_count=mirror ? 1 : 0;
    if (mirror) {
        strcpy(ctx->app_id,mirror->app_id); strcpy(ctx->executable,mirror->executable);
        ctx->version=mirror->version;
    }
    ctx->reported_version=ctx->version;
    reload_catalog(ctx);
    desktop=ctx;
    esp_err_t err=app_shell_bundle_config(&ctx->config);
    if (err!=ESP_OK) return err;
    err=app_display_init(&ctx->display);
    if (err!=ESP_OK) return err;
    if (!ctx->display.touch) return ESP_ERR_NOT_FOUND;
    err=iris_screen_mirror_init();
    if (err!=ESP_OK) return err;
    err=esp_gsp_esp_lcd_start(&ctx->config,&ctx->display,&ctx->ui);
    if (err!=ESP_OK) return err;
    err=app_display_brightness_restore();
    if(err!=ESP_OK)ESP_LOGW("desktop","Screen brightness restore failed: %s",esp_err_to_name(err));
    ctx->snapshot.brightness_percent=app_display_brightness_get();
    err=iris_screen_mirror_attach(ctx->ui);
    if (err!=ESP_OK) return err;
    err=app_orientation_start(ctx->ui,&ctx->orientation);
    if (err!=ESP_OK) ESP_LOGW("desktop","Gravity rotation unavailable: %s",esp_err_to_name(err));
    err=app_connectivity_start(&ctx->connectivity);
    if(err!=ESP_OK)ESP_LOGW("desktop","System connectivity unavailable: %s",esp_err_to_name(err));
    refresh_connections(ctx);
    app_shell_platform_t platform={.context=ctx,.open_mirror=open_mirror,.select_app=select_app,
        .return_home=return_home,.manage=manage,.prefetch_catalog=prefetch_catalog,.app_action=app_action,.touch_changed=touch_changed,.connection_action=connection_action,.read=read_snapshot,.time_ms=clock_ms};
    err=app_shell_create(ctx->ui,&platform,&ctx->shell);
    if (err!=ESP_OK) return err;
    uint16_t canvas_bind,visible_bind;
    app_shell_video_bindings(&canvas_bind,&visible_bind);
    err=app_platform_create(ctx->ui,canvas_bind,visible_bind,&ctx->platform);
    if (err!=ESP_OK) return err;
    app_platform_set_connectivity(ctx->platform,ctx->connectivity);
    app_platform_set_ui_owner(ctx->platform,ctx->orientation,return_home,prepare_hub,ctx);
    ctx->loader_services=(app_loader_system_context_t){.platform=app_platform_services(ctx->platform),
        .system=app_connectivity_services(ctx->connectivity)};
    app_runtime_driver_t driver=app_loader_system_driver(&ctx->loader_services);
    ctx->runtime=app_runtime_create(&driver);
    if (!ctx->runtime) return ESP_ERR_NO_MEM;
    err=app_transfer_rpc_start(APP_STORAGE_ROOT,&ctx->installer);
    if (err!=ESP_OK) return err;
    err=esp_iris_rpc_register(0x4d41,3,control_rpc,ctx);
    if (err!=ESP_OK) return err;
    err=esp_iris_rpc_register(0x4d41,4,status_rpc,ctx);
    if (err!=ESP_OK) return err;
    err=esp_iris_rpc_register(0x4d41,5,orientation_rpc,ctx);
    if (err!=ESP_OK) return err;
#ifdef CONFIG_BT_A2DP_ENABLE
    err=app_headphones_register();
    if (err!=ESP_OK) return err;
#endif
    err=app_platform_phone_start(ctx->platform,ctx,phone_submit,phone_result);
    if(err!=ESP_OK) ESP_LOGW("desktop","Phone service unavailable: %s",esp_err_to_name(err));
    if (xTaskCreate(worker,"app_manager",WORKER_STACK_BYTES,ctx,4,NULL)!=pdPASS)
        return ESP_ERR_NO_MEM;
    err=esp_gsp_flush(ctx->ui,2000);
    if (err!=ESP_OK) return err;
    ESP_LOGI("desktop","Square desktop ready; installed apps=%u",ctx->snapshot.app_count);
    return ESP_OK;
}
