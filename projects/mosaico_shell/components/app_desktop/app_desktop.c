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

enum { COMMAND_OPEN, COMMAND_HOME, COMMAND_MANAGE_BASE=10, COMMAND_CONNECTION_BASE=100 };
typedef struct { int command;char argument[65]; } desktop_command_t;
enum { WORKER_STACK_BYTES=24576, COMMAND_QUEUE_LENGTH=4 };
typedef struct {
    esp_gsp_handle_t ui;
    app_shell_handle_t shell;
    esp_gsp_config_t config;
    esp_gsp_esp_lcd_config_t display;
    app_runtime_t *runtime;
    app_transfer_rpc_t *installer;
    app_store_record_t catalog_record;
    char catalog_ids[SHELL_APPS_PER_PAGE][49];
    unsigned catalog_offset;
    app_platform_t *platform;
    app_orientation_t *orientation;
    app_connectivity_t *connectivity;
    app_loader_system_context_t loader_services;
    mosaico_connection_snapshot_t connection_readback;
    QueueHandle_t commands;
    portMUX_TYPE lock;
    app_shell_snapshot_t snapshot;
    char app_id[49];
    char executable[192];
    uint32_t version;
    uint32_t reported_version,attempts;
    int last_result,platform_error;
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
    if(!argument || strlen(argument)>64 || action>CONN_BT_FORGET_CONFIRM)return false;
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
static void reload_catalog(desktop_t *ctx,bool advance)
{
    unsigned count=0;
    int found=app_store_catalog(APP_STORAGE_ROOT,ctx->app_id,false,&ctx->catalog_record,&count);
    if (found==APP_STORE_OK) {
        strcpy(ctx->app_id,ctx->catalog_record.app_id);
        strcpy(ctx->executable,ctx->catalog_record.executable);
        ctx->version=ctx->catalog_record.version;
    } else { ctx->version=0;ctx->executable[0]=0; }
    if (advance)ctx->catalog_offset+=SHELL_APPS_PER_PAGE;
    if (ctx->catalog_offset>=count)ctx->catalog_offset=0;
    memset(ctx->catalog_ids,0,sizeof(ctx->catalog_ids));
    if (found==APP_STORE_OK) {
        unsigned enumerated=0;
        int result=app_store_catalog(APP_STORAGE_ROOT,"",false,&ctx->catalog_record,&enumerated);
        for (unsigned i=0;result==APP_STORE_OK && i<count && i<ctx->catalog_offset+SHELL_APPS_PER_PAGE;++i) {
            if (i>=ctx->catalog_offset)strcpy(ctx->catalog_ids[i-ctx->catalog_offset],ctx->catalog_record.app_id);
            if (i+1<count) {
                /* current may alias out: the catalog clears out before scanning. */
                char current[49];strcpy(current,ctx->catalog_record.app_id);
                result=app_store_catalog(APP_STORAGE_ROOT,current,true,&ctx->catalog_record,&enumerated);
            }
        }
    }
    portENTER_CRITICAL(&ctx->lock);
    ctx->snapshot.mirror_installed=found==APP_STORE_OK;
    ctx->snapshot.app_count=count;
    strcpy(ctx->snapshot.app_name,found==APP_STORE_OK ? ctx->app_id : "");
    memcpy(ctx->snapshot.apps,ctx->catalog_ids,sizeof(ctx->catalog_ids));
    ctx->snapshot.app_offset=ctx->catalog_offset;
    ctx->reported_version=ctx->version;
    ctx->snapshot.error=(found==APP_STORE_OK || found==APP_STORE_NOT_FOUND)
        ? SHELL_ERROR_NONE : SHELL_ERROR_START;
    ++ctx->snapshot.revision;
    portEXIT_CRITICAL(&ctx->lock);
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
    if(request->payload_size!=1 || capacity<4 || !size) return ESP_ERR_INVALID_ARG;
    int command;
    if(request->payload[0]==1) command=COMMAND_OPEN;
    else if(request->payload[0]==2) command=COMMAND_HOME;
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
        portEXIT_CRITICAL(&ctx->lock);*size=128;return ESP_OK;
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
    portENTER_CRITICAL(&ctx->lock);
    if(memcmp(&ctx->snapshot.connections,&ctx->connection_readback,sizeof(ctx->connection_readback))) {
        ctx->snapshot.connections=ctx->connection_readback;++ctx->snapshot.revision;
        if(ctx->snapshot.wifi_offset>=ctx->snapshot.connections.wifi.count)ctx->snapshot.wifi_offset=0;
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
    else if(action==CONN_BACK) {
        if(page==SHELL_WIFI_PASSWORD || page==SHELL_WIFI_FORGET)next=SHELL_WIFI;
        else if(page==SHELL_BT_FORGET)next=SHELL_BT_DEVICE;
        else if(page==SHELL_BT_DEVICE)next=SHELL_BLUETOOTH;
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
    } else if(page==SHELL_BLUETOOTH) {
        if(action==CONN_BT_TOGGLE)result=app_connectivity_bt_enabled(ctx->connectivity,!ctx->snapshot.connections.bluetooth.enabled);
        else if(action==CONN_BT_ADVERTISE)result=app_connectivity_bt_enabled(ctx->connectivity,true);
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
static void worker(void *context)
{
    desktop_t *ctx=context;
    for (;;) {
        uint64_t now_ms=(uint64_t)esp_timer_get_time()/1000;
        app_connectivity_poll(ctx->connectivity,now_ms);refresh_connections(ctx);
        app_orientation_poll(ctx->orientation,now_ms);
        if (app_transfer_rpc_poll(ctx->installer,app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME
                && (ctx->snapshot.page==SHELL_HOME || ctx->snapshot.page==SHELL_INSTALL))) {
            reload_catalog(ctx,false);
            if (ctx->snapshot.page==SHELL_INSTALL) publish(ctx,SHELL_HOME,SHELL_ERROR_NONE);
        }
        desktop_command_t request;
        if (xQueueReceive(ctx->commands,&request,pdMS_TO_TICKS(20))==pdTRUE) {
            int command=request.command;
            if ((command==COMMAND_OPEN || command==COMMAND_MANAGE_BASE+SHELL_EDIT_APPS) && request.argument[0]) {
                if (ctx->snapshot.page!=SHELL_HOME || app_runtime_state(ctx->runtime)!=APP_RUNTIME_HOME
                        || app_transfer_rpc_busy(ctx->installer))continue;
                int result=app_store_read_active(APP_STORAGE_ROOT,request.argument,&ctx->catalog_record);
                if (result!=APP_STORE_OK) { record_result(ctx,result);reload_catalog(ctx,false);continue; }
                strcpy(ctx->app_id,ctx->catalog_record.app_id);
                strcpy(ctx->executable,ctx->catalog_record.executable);ctx->version=ctx->catalog_record.version;
                portENTER_CRITICAL(&ctx->lock);
                strcpy(ctx->snapshot.app_name,ctx->app_id);ctx->reported_version=ctx->version;
                ++ctx->snapshot.revision;portEXIT_CRITICAL(&ctx->lock);
            }
            if(command>=COMMAND_CONNECTION_BASE) {
                handle_connection(ctx,(shell_connection_action_t)(command-COMMAND_CONNECTION_BASE),request.argument);
                memset(request.argument,0,sizeof(request.argument));
            } else if (command>=COMMAND_MANAGE_BASE && app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME) {
                if (app_transfer_rpc_busy(ctx->installer)) {
                    publish(ctx,ctx->snapshot.page,SHELL_ERROR_MANAGE);continue;
                }
                int action=command-COMMAND_MANAGE_BASE;
                shell_page_t page=ctx->snapshot.page;
                if (action==SHELL_NEXT_APP && page==SHELL_HOME) reload_catalog(ctx,true);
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
                    if (result==APP_STORE_OK) reload_catalog(ctx,false);
                    record_result(ctx,result);
                    ESP_LOGI("desktop","Uninstall mirror result=%d",result);
                    publish(ctx,result==APP_STORE_OK ? SHELL_HOME : SHELL_DELETE,
                        result==APP_STORE_OK ? SHELL_ERROR_NONE : SHELL_ERROR_MANAGE);
                }
            } else if (command==COMMAND_HOME && app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME) {
                reload_catalog(ctx,false);
                publish(ctx,SHELL_HOME,SHELL_ERROR_NONE);
            } else if (command==COMMAND_OPEN && ctx->snapshot.page==SHELL_HOME && app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME) {
                if (app_transfer_rpc_busy(ctx->installer)) continue;
                portENTER_CRITICAL(&ctx->lock);++ctx->attempts;portEXIT_CRITICAL(&ctx->lock);
                app_platform_reset_error(ctx->platform);
                ESP_LOGI("desktop","Opening id=%s version=%lu path=%s",ctx->app_id,(unsigned long)ctx->version,ctx->executable);
                if (!ctx->version) { record_result(ctx,MOSAICO_ERROR);publish(ctx,SHELL_HOME,SHELL_ERROR_START); continue; }
                publish(ctx,SHELL_OPENING,SHELL_ERROR_NONE);
                int result=app_platform_select(ctx->platform,ctx->app_id)==ESP_OK ? app_runtime_open(ctx->runtime,ctx->executable,ctx->app_id,ctx->version) : MOSAICO_ERROR;
                record_result(ctx,result);
                ESP_LOGI("desktop","App start result=%d platform_error=0x%x",result,(unsigned)ctx->platform_error);
                if (result==MOSAICO_OK) publish(ctx,SHELL_WAITING,SHELL_ERROR_NONE);
                else if (app_runtime_state(ctx->runtime)==APP_RUNTIME_STOPPING)
                    publish(ctx,SHELL_STOPPING,SHELL_ERROR_STOP);
                else publish(ctx,SHELL_HOME,SHELL_ERROR_START);
            } else if (command==COMMAND_HOME && app_runtime_state(ctx->runtime)!=APP_RUNTIME_HOME) {
                publish(ctx,SHELL_STOPPING,SHELL_ERROR_NONE);
                int result=app_runtime_close(ctx->runtime);
                record_result(ctx,result);
                if (result==MOSAICO_OK) publish(ctx,SHELL_HOME,SHELL_ERROR_NONE);
                else if (result!=MOSAICO_BUSY) publish(ctx,SHELL_STOPPING,SHELL_ERROR_STOP);
            }
        }
        if (app_runtime_state(ctx->runtime)!=APP_RUNTIME_HOME) {
            int result=app_runtime_poll(ctx->runtime);
            record_result(ctx,result);
            if (app_runtime_state(ctx->runtime)==APP_RUNTIME_HOME)
                publish(ctx,SHELL_HOME,result==MOSAICO_OK ? SHELL_ERROR_NONE : SHELL_ERROR_RUNTIME);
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
    ctx->snapshot.error=catalog_invalid ? SHELL_ERROR_START : SHELL_ERROR_NONE;
    ctx->snapshot.mirror_installed=mirror!=NULL;ctx->snapshot.app_count=mirror ? 1 : 0;
    if (mirror) {
        strcpy(ctx->app_id,mirror->app_id); strcpy(ctx->executable,mirror->executable);
        ctx->version=mirror->version;
    }
    ctx->reported_version=ctx->version;
    reload_catalog(ctx,false);
    desktop=ctx;
    ctx->config=app_shell_bundle_config();
    esp_err_t err=app_display_init(&ctx->display);
    if (err!=ESP_OK) return err;
    if (!ctx->display.touch) return ESP_ERR_NOT_FOUND;
    err=iris_screen_mirror_init();
    if (err!=ESP_OK) return err;
    err=esp_gsp_esp_lcd_start(&ctx->config,&ctx->display,&ctx->ui);
    if (err!=ESP_OK) return err;
    err=iris_screen_mirror_attach(ctx->ui);
    if (err!=ESP_OK) return err;
    err=app_orientation_start(ctx->ui,&ctx->orientation);
    if (err!=ESP_OK) ESP_LOGW("desktop","Gravity rotation unavailable: %s",esp_err_to_name(err));
    err=app_connectivity_start(&ctx->connectivity);
    if(err!=ESP_OK)ESP_LOGW("desktop","System connectivity unavailable: %s",esp_err_to_name(err));
    refresh_connections(ctx);
    app_shell_platform_t platform={.context=ctx,.open_mirror=open_mirror,.select_app=select_app,
        .return_home=return_home,.manage=manage,.app_action=app_action,.touch_changed=touch_changed,.connection_action=connection_action,.read=read_snapshot,.time_ms=clock_ms};
    err=app_shell_create(ctx->ui,&platform,&ctx->shell);
    if (err!=ESP_OK) return err;
    uint16_t canvas_bind,visible_bind;
    app_shell_video_bindings(&canvas_bind,&visible_bind);
    err=app_platform_create(ctx->ui,canvas_bind,visible_bind,&ctx->platform);
    if (err!=ESP_OK) return err;
    app_platform_set_connectivity(ctx->platform,ctx->connectivity);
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
    if (xTaskCreate(worker,"app_manager",WORKER_STACK_BYTES,ctx,4,NULL)!=pdPASS)
        return ESP_ERR_NO_MEM;
    err=esp_gsp_flush(ctx->ui,2000);
    if (err!=ESP_OK) return err;
    ESP_LOGI("desktop","Square desktop ready; installed apps=%u",ctx->snapshot.app_count);
    return ESP_OK;
}
