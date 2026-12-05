#include "app_shell.h"
#include "app_navigation.h"
#include "photo_share.h"
#include "mosaico_hotspot.h"
#define GSP_BUNDLE_ENABLE_RAW_IDS
#include "bundle_gsp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_gsp_debug.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#define CATALOG_TRACE(action,dx,dy,ms) \
    ESP_LOGI("catalog_touch","%s dx=%d dy=%d dt_ms=%u",action,(int)(dx),(int)(dy),(unsigned)(ms))
#else
#define CATALOG_TRACE(action,dx,dy,ms) ((void)0)
#endif

enum {
    CATALOG_WIDTH=480, CATALOG_TOP=107, CATALOG_BOTTOM=416,
    TOUCH_SLOP=12, CONFIRM_STEP=4, SWIPE_DISTANCE=64, FLICK_DISTANCE=48, FLICK_MS=175,
    SNAP_MIN_MS=100, SNAP_EXTRA_MS=160, ANIMATION_TICK_MS=10,
    PAGE_PREFETCH_RETRY_MS=750, REFRESH_MS=50,
    TOUCH_STEP_BASE=50, TOUCH_STEP_WINDOW_MS=56,
};

struct app_shell {
    esp_gsp_handle_t ui;
    app_shell_platform_t platform;
    app_shell_snapshot_t snapshot,next;
    size_t masked_length;
    char password[64],password_mask[96];
    app_navigation_t navigation;
    void *timer;
    bool rendered, pressed;
#ifdef GSP_SHELL_BIND_HOTSPOT_QR
    bool hotspot_qr_shown;
#endif
    bool hold_candidate,hold_consumed,dragged;
    int held_slot;
    int32_t touch_x,touch_y,last_touch_x,last_touch_y,first_dx,drag_dx;
    int32_t jump_x,jump_y;
    uint64_t hold_started,last_touch_ms,settle_started,next_refresh,next_prefetch;
    int16_t catalog_position,settle_from,settle_to;
    int8_t settle_step;
    char bound_apps[3][SHELL_APPS_PER_PAGE][49];
    unsigned settle_ms,view_offset,catalog_window;
#ifdef ESP_PLATFORM
    uint32_t gesture_frames;
#endif
    bool horizontal_candidate,horizontal,jump_pending,logged_jump,settling,catalog_ready,catalog_dirty;
    esp_gsp_err_t last_error;
};
void app_shell_video_bindings(uint16_t *canvas,uint16_t *visible)
{
    *canvas=GSP_SHELL_BIND_VIDEO_CANVAS;*visible=GSP_SHELL_BIND_VIDEO_VISIBLE;
}
static void remember(struct app_shell *shell, esp_gsp_err_t result)
{
    if (result!=ESP_GSP_OK) shell->last_error=result;
}
#ifdef GSP_SHELL_BIND_HOTSPOT_QR
static void refresh_hotspot_qr(struct app_shell *s,bool visible,const char *password)
{
    if (s->hotspot_qr_shown==visible) return;
    if (!visible) {
        esp_gsp_err_t error=esp_gsp_canvas_stop(s->ui,GSP_SHELL_BIND_HOTSPOT_QR);
        remember(s,error);
        if (error==ESP_GSP_OK) s->hotspot_qr_shown=false;
        return;
    }
    enum { EDGE=144, BYTES=EDGE*EDGE*sizeof(uint16_t) };
#ifdef ESP_PLATFORM
    uint16_t *pixels=heap_caps_aligned_alloc(64,BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
    uint16_t *pixels=malloc(BYTES);
#endif
    if (!pixels) { remember(s,ESP_GSP_ERR_NO_MEM);return; }
    char payload[64];
    snprintf(payload,sizeof(payload),"WIFI:T:WPA;S:" MOSAICO_HOTSPOT_SSID ";P:%s;;",password);
    esp_gsp_err_t error=photo_share_qr_square(pixels,EDGE,payload)
        ? esp_gsp_canvas_try_push(s->ui,GSP_SHELL_BIND_HOTSPOT_QR,pixels,EDGE*sizeof(uint16_t),free,pixels)
        : ESP_GSP_ERR_INVALID_ARG;
    if (error!=ESP_GSP_OK) free(pixels);
    else s->hotspot_qr_shown=true;
    remember(s,error);
}
#endif
static const char *app_title(const char *id)
{
    if (!strcmp(id,"spirit_level")) return "水平仪";
    if (!strcmp(id,"hourglass")) return "沙漏";
    if (!strcmp(id,"motion_camera")) return "感应相机";
    return !strcmp(id,"mirror") ? "映屏" : !strcmp(id,"light_camera") ? "光影相机" : !strcmp(id,"online_radio") ? "收音机" : !strcmp(id,"voice_recorder") ? "录音机" : id;
}
typedef struct {
    uint16_t tile,label,text,camera,mirror,generic,radio,recorder,motion;
} tile_bindings_t;
#define TILE(p,i,t,l,n) {GSP_SHELL_BIND_##p##t,GSP_SHELL_BIND_##p##l,GSP_SHELL_BIND_##p##n, \
    GSP_SHELL_BIND_##p##ICON##i##_CAMERA,GSP_SHELL_BIND_##p##ICON##i##_MIRROR, \
    GSP_SHELL_BIND_##p##ICON##i##_GENERIC,GSP_SHELL_BIND_##p##ICON##i##_RADIO, \
    GSP_SHELL_BIND_##p##ICON##i##_RECORDER,GSP_SHELL_BIND_##p##ICON##i##_MOTION}
#define TILES(p) {TILE(p,0,MIRROR_INSTALLED,MIRROR_NAME,SELECTED_NAME), \
    TILE(p,1,APP_TILE1,APP_LABEL1,APP_NAME1),TILE(p,2,APP_TILE2,APP_LABEL2,APP_NAME2), \
    TILE(p,3,APP_TILE3,APP_LABEL3,APP_NAME3),TILE(p,4,APP_TILE4,APP_LABEL4,APP_NAME4), \
    TILE(p,5,APP_TILE5,APP_LABEL5,APP_NAME5)}
static const tile_bindings_t tiles[3][SHELL_APPS_PER_PAGE]={TILES(P0_),TILES(),TILES(P2_)};
#undef TILES
#undef TILE

static const char *snapshot_slot_id(struct app_shell *s,unsigned slot)
{
    /* Old host fixtures may supply only a selected application. */
    if (slot==0 && !s->snapshot.apps[0][0] && s->snapshot.mirror_installed)return s->snapshot.app_name;
    return slot<SHELL_APPS_PER_PAGE ? s->snapshot.apps[slot] : "";
}
static unsigned view_panel(const struct app_shell *s)
{
    return (s->view_offset-s->catalog_window)/SHELL_APPS_PER_PAGE;
}

static const char *slot_id(const struct app_shell *s,unsigned slot)
{
    unsigned panel=view_panel(s);
    return panel<3 && slot<SHELL_APPS_PER_PAGE ? s->bound_apps[panel][slot] : "";
}
static bool select_slot(struct app_shell *s,unsigned slot,bool edit)
{
    const char *id=slot_id(s,slot);
    if (!*id)return false;
    if (s->platform.select_app)return s->platform.select_app(s->platform.context,id,edit);
    return edit ? s->platform.manage && s->platform.manage(s->platform.context,SHELL_EDIT_APPS)
        : s->platform.open_mirror(s->platform.context);
}
static int slot_at(int32_t x,int32_t y)
{
    for (unsigned i=0;i<SHELL_APPS_PER_PAGE;++i) {
        int left=26+(int)(i%3)*160,top=124+(int)(i/3)*150;
        if (x>=left && x<left+108 && y>=top && y<top+108)return (int)i;
    }
    return -1;
}
static bool connection_request(struct app_shell *s,shell_connection_action_t action,const char *argument)
{
    bool queued=s->platform.connection_action && s->platform.connection_action(s->platform.context,action,argument ? argument : "");
    if(!queued) {
        remember(s,gsp_shell_wifi_status_set_text(s->ui,"操作未完成，请稍后重试"));
        remember(s,gsp_shell_bt_status_set_text(s->ui,"设备操作失败"));
#ifdef GSP_SHELL_BIND_HEADPHONE_NAV
        if(s->snapshot.page==SHELL_HEADPHONES)
            remember(s,gsp_shell_headphone_status_set_text(s->ui,"连接失败，请重试"));
#endif
    }
    return queued;
}
#ifdef GSP_SHELL_BIND_HEADPHONE_NAV
static void headphone_address(char *text,const uint8_t *address,const char *separator)
{
    snprintf(text,18,"%02X%s%02X%s%02X%s%02X%s%02X%s%02X",address[0],separator,address[1],separator,
        address[2],separator,address[3],separator,address[4],separator,address[5]);
}

static void refresh_headphones(struct app_shell *s)
{
    const app_shell_snapshot_t *view=&s->snapshot;
    const app_headphones_snapshot_t *h=&view->headphones;
    esp_gsp_handle_t ui=s->ui;
    remember(s,gsp_shell_headphone_nav_set_visible(ui,h->available));
    remember(s,gsp_shell_headphones_set_visible(ui,view->page==SHELL_HEADPHONES));
    if(view->page!=SHELL_HEADPHONES)return;
    bool idle=h->state==APP_HEADPHONES_IDLE;
    bool connected=h->state==APP_HEADPHONES_CONNECTED;
    bool failed=h->error!=0 || view->error!=SHELL_ERROR_NONE;
    const char *status=failed ? "连接失败，请重试" : !h->ready ? "正在启动蓝牙…" :
        h->state==APP_HEADPHONES_SCANNING ? "正在搜索耳机…" :
        h->state==APP_HEADPHONES_CONNECTING ? "正在配对并连接…" :
        h->state==APP_HEADPHONES_DISCONNECTING ? "正在断开…" :
        connected ? "已连接" : h->saved_count && !h->searched ? "点已配对耳机重连" : h->count ? "请选择耳机" :
        h->searched ? "未找到耳机，可重新搜索" : "请让耳机进入配对模式";
    remember(s,gsp_shell_headphone_status_set_text(ui,status));
    remember(s,gsp_shell_headphone_search_set_visible(ui,h->ready && idle));
    remember(s,gsp_shell_headphone_cut_set_visible(ui,connected));
    remember(s,gsp_shell_headphone_more_set_visible(ui,idle && h->count>SHELL_HEADPHONES_PER_PAGE));
    char address[18];
    const char *peer="";
    if(!idle && h->state!=APP_HEADPHONES_SCANNING) {
        headphone_address(address,h->peer,":");
        peer=address;
        for(unsigned i=0;i<h->count;++i)
            if(h->devices[i].name[0] && !memcmp(h->peer,h->devices[i].address,sizeof(h->peer)))peer=h->devices[i].name;
    }
    remember(s,gsp_shell_headphone_peer_set_text(ui,peer));
    static const uint16_t rows[]={GSP_SHELL_BIND_HEADPHONE_ROW0,GSP_SHELL_BIND_HEADPHONE_ROW1,GSP_SHELL_BIND_HEADPHONE_ROW2};
    static const uint16_t names[]={GSP_SHELL_BIND_HEADPHONE_NAME0,GSP_SHELL_BIND_HEADPHONE_NAME1,GSP_SHELL_BIND_HEADPHONE_NAME2};
    for(unsigned i=0;i<SHELL_HEADPHONES_PER_PAGE;++i) {
        unsigned index=view->headphone_offset+i;
        bool visible=idle && index<h->count;
        remember(s,esp_gsp_set_visible(ui,rows[i],visible));
        if(visible) {
            const app_headphones_device_t *device=&h->devices[index];
            headphone_address(address,device->address,":");
            char label[52];
            if(device->name[0])snprintf(label,sizeof(label),"%s  - %.5s",device->name,address+12);
            else snprintf(label,sizeof(label),"%s",address);
            remember(s,esp_gsp_set_text(ui,names[i],label));
        }
    }
}
#endif
static void refresh_connections(struct app_shell *s,shell_page_t previous)
{
    esp_gsp_handle_t ui=s->ui;const app_shell_snapshot_t *next=&s->snapshot;
    const mosaico_wifi_snapshot_t *w=&next->connections.wifi;
    const mosaico_bt_snapshot_t *b=&next->connections.bluetooth;
    remember(s,gsp_shell_settings_set_visible(ui,next->page==SHELL_SETTINGS));
    if(next->page==SHELL_SETTINGS && !s->pressed) {
        char brightness[16];
        snprintf(brightness,sizeof(brightness),"%u%%",next->brightness_percent);
        remember(s,gsp_shell_brightness_value_set_text(ui,brightness));
        remember(s,gsp_shell_brightness_slider_set_value(ui,(int32_t)next->brightness_percent));
    }
    remember(s,gsp_shell_brightness_error_set_visible(ui,next->page==SHELL_SETTINGS && next->error!=SHELL_ERROR_NONE));
    remember(s,gsp_shell_wifi_set_visible(ui,next->page==SHELL_WIFI));
    remember(s,gsp_shell_wifi_password_set_visible(ui,next->page==SHELL_WIFI_PASSWORD));
    remember(s,gsp_shell_bluetooth_set_visible(ui,next->page==SHELL_BLUETOOTH));
    remember(s,gsp_shell_wifi_forget_set_visible(ui,next->page==SHELL_WIFI_FORGET));
    remember(s,gsp_shell_bt_device_set_visible(ui,next->page==SHELL_BT_DEVICE));
    remember(s,gsp_shell_bt_forget_set_visible(ui,next->page==SHELL_BT_FORGET));
    if(previous!=next->page && (previous==SHELL_WIFI_PASSWORD || next->page==SHELL_WIFI_PASSWORD)) {
        memset(s->password,0,sizeof(s->password));s->password_mask[0]=0;s->masked_length=0;
        remember(s,gsp_shell_password_mask_set_text(ui,""));
    }
    remember(s,gsp_shell_wifi_current_set_text(ui,*w->ssid ? w->ssid : "尚未连接"));
    char text[96];snprintf(text,sizeof(text),"IP: %s",*w->ip ? w->ip : "--");
    remember(s,gsp_shell_wifi_ip_set_text(ui,text));
    remember(s,gsp_shell_wifi_toggle_text_set_text(ui,w->enabled ? "关闭" : "开启"));
    remember(s,gsp_shell_wifi_scan_text_set_text(ui,w->scanning ? "正在扫描" : "重新搜索"));
    const char *status=!w->enabled ? "Wi-Fi 已关闭" : w->suspended ? "热点使用期间暂停重连" :
        w->scanning ? "正在扫描" : w->state==MOSAICO_WIFI_IP_READY ? "已获得地址，尚未验证互联网" :
        w->state==MOSAICO_WIFI_CONNECTING ? "正在连接…" : w->state==MOSAICO_WIFI_FAILED ?
        "密码或信号错误，请重试" : "选择网络";
    if(next->error!=SHELL_ERROR_NONE)status="操作未完成，请稍后重试";
    remember(s,gsp_shell_wifi_status_set_text(ui,status));
    const uint16_t rows[]={GSP_SHELL_BIND_WIFI_ROW0,GSP_SHELL_BIND_WIFI_ROW1,GSP_SHELL_BIND_WIFI_ROW2,GSP_SHELL_BIND_WIFI_ROW3};
    const uint16_t names[]={GSP_SHELL_BIND_WIFI_NAME0,GSP_SHELL_BIND_WIFI_NAME1,GSP_SHELL_BIND_WIFI_NAME2,GSP_SHELL_BIND_WIFI_NAME3};
    for(unsigned i=0;i<4;++i) {
        unsigned index=next->wifi_offset+i;bool visible=w->enabled && !w->scanning && index<w->count;
        remember(s,esp_gsp_set_visible(ui,rows[i],visible));
        if(visible) {
            snprintf(text,sizeof(text),"%s  %s %d",w->networks[index].ssid,w->networks[index].secure ? "加密" : "开放",w->networks[index].rssi);
            remember(s,esp_gsp_set_text(ui,names[i],text));
        }
    }
    remember(s,gsp_shell_password_ssid_set_text(ui,next->selected_ssid));
    remember(s,gsp_shell_password_help_set_text(ui,next->error ? "操作未完成，请重试" : "8–63位；按键盘 OK 连接"));
    remember(s,gsp_shell_bt_toggle_text_set_text(ui,b->enabled ? "关闭" : "开启"));
    const char *bt=!b->available ? "蓝牙尚未就绪" : b->pending ? "正在处理" : !b->enabled ? "蓝牙已关闭" :
        b->error ? "设备操作失败" : b->connected ? (b->encrypted ? "已连接" : "未加密，请完成配对") :
        b->advertising ? "等待手机连接" : "连接已断开";
    if(next->page==SHELL_BLUETOOTH && next->pairing_code_plus_one && b->enabled) {
        snprintf(text,sizeof(text),"比对配对码  %06lu",(unsigned long)(next->pairing_code_plus_one-1));
        bt=text;
    }
    remember(s,gsp_shell_bt_status_set_text(ui,bt));
    remember(s,esp_gsp_set_text(ui,GSP_SHELL_BIND_BT_ADVERTISE_TEXT,
        next->pairing_code_plus_one ? "数字相同，点此或按 BOOT" : "允许手机连接"));
    remember(s,gsp_shell_bt_selected_set_text(ui,next->selected_peer));
    const uint16_t bt_rows[]={GSP_SHELL_BIND_BT_ROW0,GSP_SHELL_BIND_BT_ROW1,GSP_SHELL_BIND_BT_ROW2};
    const uint16_t bt_names[]={GSP_SHELL_BIND_BT_NAME0,GSP_SHELL_BIND_BT_NAME1,GSP_SHELL_BIND_BT_NAME2};
    for(unsigned i=0;i<3;++i) {
        remember(s,esp_gsp_set_visible(ui,bt_rows[i],i<b->count));
        if(i<b->count)remember(s,esp_gsp_set_text(ui,bt_names[i],b->bonded[i]));
    }
#ifdef GSP_SHELL_BIND_HEADPHONE_NAV
    refresh_headphones(s);
#endif
}
static bool connection_event(struct app_shell *s,const esp_gsp_event_t *event)
{
    if(!s->platform.connection_action)return false;
    shell_page_t page=s->snapshot.page;int action=-1;const char *arg="";
#ifdef GSP_SHELL_BIND_HEADPHONE_NAV
    char headphone[18];
#endif
    if(gsp_shell_event_is_open_settings(event) && page==SHELL_HOME)action=CONN_SETTINGS;
    else if(gsp_shell_event_is_open_wifi(event) && page==SHELL_SETTINGS)action=CONN_WIFI;
    else if(gsp_shell_event_is_open_bluetooth(event) && page==SHELL_SETTINGS)action=CONN_BLUETOOTH;
    else if(page==SHELL_SETTINGS &&
            (gsp_shell_event_is_brightness_preview(event) || gsp_shell_event_is_brightness_set(event))) {
        if(event->arg>=10 && event->arg<=100) {
            char value[16];
            if(gsp_shell_event_is_brightness_set(event)) {
                snprintf(value,sizeof(value),"%d",(int)event->arg);
                if(!connection_request(s,CONN_BRIGHTNESS_SET,value))s->rendered=false;
            } else {
                snprintf(value,sizeof(value),"%d%%",(int)event->arg);
                remember(s,gsp_shell_brightness_value_set_text(s->ui,value));
            }
        }
        return true;
    }
    else if(gsp_shell_event_is_settings_back(event) && page>=SHELL_SETTINGS)action=CONN_BACK;
    else if(page==SHELL_WIFI) {
        if(gsp_shell_event_is_wifi_toggle(event))action=CONN_WIFI_TOGGLE;
        else if(gsp_shell_event_is_wifi_scan(event))action=CONN_WIFI_SCAN;
        else if(gsp_shell_event_is_wifi_next(event))action=CONN_WIFI_NEXT;
        else if(gsp_shell_event_is_wifi_disconnect(event))action=CONN_WIFI_DISCONNECT;
        else if(gsp_shell_event_is_wifi_forget_prompt(event))action=CONN_WIFI_FORGET_PROMPT;
        else {
            int index=gsp_shell_event_is_wifi_pick0(event) ? 0 : gsp_shell_event_is_wifi_pick1(event) ? 1 :
                gsp_shell_event_is_wifi_pick2(event) ? 2 : gsp_shell_event_is_wifi_pick3(event) ? 3 : -1;
            if(index>=0 && (unsigned)index+s->snapshot.wifi_offset<s->snapshot.connections.wifi.count) {
                action=CONN_WIFI_SELECT;arg=s->snapshot.connections.wifi.networks[index+s->snapshot.wifi_offset].ssid;
            }
        }
    } else if(page==SHELL_WIFI_PASSWORD && gsp_shell_event_is_wifi_keyboard_key(event)) {
        /* Keep the secret exclusively in this owner context. The pinned native
         * bridge exposes raw key events but lacks keyboard_text/read-back. */
        size_t length=strlen(s->password);
        if(event->arg==13) {
            connection_request(s,CONN_WIFI_JOIN,s->password);
        } else if(event->arg==8 && length) {
            s->password[length-1]=0;
        } else if(event->arg>=32 && event->arg<=126 && length<63) {
            s->password[length]=(char)event->arg;s->password[length+1]=0;
        }
        length=strlen(s->password);s->password_mask[0]=0;
        for(size_t i=0;i<length && i<24;++i)strcat(s->password_mask,"•");
        remember(s,gsp_shell_password_mask_set_text(s->ui,s->password_mask));
        return true;
    } else if(page==SHELL_WIFI_FORGET && gsp_shell_event_is_wifi_forget_confirm(event))action=CONN_WIFI_FORGET_CONFIRM;
    else if(page==SHELL_BLUETOOTH) {
#ifdef GSP_SHELL_BIND_HEADPHONE_NAV
        if(gsp_shell_event_is_headphone_open(event) && s->snapshot.headphones.available)action=CONN_HEADPHONES;
        else
#endif
        if(gsp_shell_event_is_bt_toggle(event))action=CONN_BT_TOGGLE;
        else if(gsp_shell_event_is_bt_advertise(event)) {
            char code[12];
            if(s->snapshot.pairing_code_plus_one) {
                snprintf(code,sizeof(code),"%lu",(unsigned long)s->snapshot.pairing_code_plus_one);
                return connection_request(s,CONN_BT_ADVERTISE,code);
            }
            action=CONN_BT_ADVERTISE;
        }
        else {
            int index=gsp_shell_event_is_bt_pick0(event) ? 0 : gsp_shell_event_is_bt_pick1(event) ? 1 : gsp_shell_event_is_bt_pick2(event) ? 2 : -1;
            if(index>=0 && (unsigned)index<s->snapshot.connections.bluetooth.count) {
                action=CONN_BT_SELECT;arg=s->snapshot.connections.bluetooth.bonded[index];
            }
        }
#ifdef GSP_SHELL_BIND_HEADPHONE_NAV
    } else if(page==SHELL_HEADPHONES) {
        if(gsp_shell_event_is_headphone_scan(event))action=CONN_HEADPHONE_SCAN;
        else if(gsp_shell_event_is_headphone_disconnect(event))action=CONN_HEADPHONE_DISCONNECT;
        else if(gsp_shell_event_is_headphone_next(event))action=CONN_HEADPHONE_NEXT;
        else {
            int slot=gsp_shell_event_is_headphone_pick0(event) ? 0 : gsp_shell_event_is_headphone_pick1(event) ? 1 :
                gsp_shell_event_is_headphone_pick2(event) ? 2 : -1;
            unsigned index=s->snapshot.headphone_offset+(unsigned)slot;
            if(slot>=0 && index<s->snapshot.headphones.count && s->snapshot.headphones.state==APP_HEADPHONES_IDLE) {
                headphone_address(headphone,s->snapshot.headphones.devices[index].address,"");
                action=CONN_HEADPHONE_CONNECT;arg=headphone;
            }
        }
#endif
    } else if(page==SHELL_BT_DEVICE) {
        if(gsp_shell_event_is_bt_disconnect(event))action=CONN_BT_DISCONNECT;
        else if(gsp_shell_event_is_bt_forget_prompt(event))action=CONN_BT_FORGET_PROMPT;
    } else if(page==SHELL_BT_FORGET && gsp_shell_event_is_bt_forget_confirm(event))action=CONN_BT_FORGET_CONFIRM;
    if(action<0)return false;
    connection_request(s,(shell_connection_action_t)action,arg);return true;
}
#ifdef GSP_SHELL_BIND_STATUS_BAR
static void refresh_status_bar(struct app_shell *s)
{
    const app_shell_snapshot_t *next=&s->snapshot;
    esp_gsp_handle_t ui=s->ui;
    bool visible=next->page==SHELL_HOME || next->page>=SHELL_SETTINGS;
    remember(s,gsp_shell_status_bar_set_visible(ui,visible));
    if(!visible)return;
    int minute=next->clock_minute;
    char clock[6]="--:--";
    if(minute>=0 && minute<24*60) {
        unsigned hours=(unsigned)minute/60,minutes=(unsigned)minute%60;
        clock[0]=(char)('0'+hours/10);clock[1]=(char)('0'+hours%10);
        clock[3]=(char)('0'+minutes/10);clock[4]=(char)('0'+minutes%10);
    }
    remember(s,gsp_shell_status_clock_set_text(ui,clock));
    remember(s,gsp_shell_status_wifi_set_visible(ui,next->connections.wifi.state==MOSAICO_WIFI_IP_READY));
    remember(s,gsp_shell_status_hotspot_set_visible(ui,next->connections.wifi.ap_active));
    remember(s,gsp_shell_status_bluetooth_set_visible(ui,
        (next->connections.bluetooth.available && next->connections.bluetooth.enabled) ||
        next->headphones.state==APP_HEADPHONES_CONNECTED));
    int battery=next->battery_percent;
    remember(s,gsp_shell_status_battery_set_visible(ui,battery>=0));
    remember(s,esp_gsp_set_visible(ui,GSP_SHELL_BIND_STATUS_BATTERY_CHARGING,
        battery>=0 && next->battery_charging));
    static const uint16_t blocks[]={GSP_SHELL_BIND_STATUS_BATTERY_FILL1,GSP_SHELL_BIND_STATUS_BATTERY_FILL2,
        GSP_SHELL_BIND_STATUS_BATTERY_FILL3,GSP_SHELL_BIND_STATUS_BATTERY_FILL4,GSP_SHELL_BIND_STATUS_BATTERY_FILL5};
    for(int i=0;i<5;++i)remember(s,esp_gsp_set_visible(ui,blocks[i],i==0 ? battery>0 : battery>=(i+1)*20));
}
#endif
static unsigned catalog_panel(const app_shell_snapshot_t *catalog)
{
    unsigned page=catalog->app_offset/SHELL_APPS_PER_PAGE;
    unsigned pages=catalog->app_count ? (catalog->app_count-1)/SHELL_APPS_PER_PAGE+1 : 1;
    unsigned window=page>0 ? page-1 : 0;
    unsigned last_window=pages>3 ? pages-3 : 0;
    if (window>last_window) window=last_window;
    return page-window;
}

static int catalog_anchor(const struct app_shell *s)
{
    return -(int)view_panel(s)*CATALOG_WIDTH;
}

static void show_catalog_page(struct app_shell *s)
{
    bool paged=s->snapshot.page==SHELL_HOME && s->snapshot.app_count>SHELL_APPS_PER_PAGE;
    remember(s,gsp_shell_catalog_pages_set_visible(s->ui,paged));
    if (paged) {
        char page[32];
        snprintf(page,sizeof(page),"%u / %u",s->view_offset/SHELL_APPS_PER_PAGE+1,
                 (s->snapshot.app_count-1)/SHELL_APPS_PER_PAGE+1);
        remember(s,esp_gsp_set_text(s->ui,GSP_SHELL_BIND_CATALOG_PAGE,page));
    }
}

static void position_catalog(struct app_shell *s,int position)
{
    if (position==s->catalog_position) return;
    esp_gsp_err_t result=gsp_shell_catalog_strip_set_x(s->ui,position);
    remember(s,result);
    if (result==ESP_GSP_OK) s->catalog_position=position;
}

static void settle_catalog(struct app_shell *s,uint64_t now,int step)
{
    int target=catalog_anchor(s)-step*CATALOG_WIDTH;
    s->settle_from=s->catalog_position;
    s->settle_to=target;
    s->settle_step=step;
    s->settle_started=now;
    s->settle_ms=SNAP_MIN_MS+abs(target-s->catalog_position)*SNAP_EXTRA_MS/CATALOG_WIDTH;
    s->settling=true;
}

static void animate_catalog(struct app_shell *s,uint64_t now)
{
    if (!s->settling) return;
    uint64_t elapsed=now-s->settle_started;
    if (elapsed<s->settle_ms) {
        int progress=(int)elapsed*256/(int)s->settle_ms;
        // A stopped finger hands off to the snap without an immediate velocity jump.
        int eased=progress*progress*(768-2*progress)/65536;
        int position=s->settle_from+(s->settle_to-s->settle_from)*eased/256;
        position_catalog(s,position);
        return;
    }
    position_catalog(s,s->settle_to);
    if (s->catalog_position!=s->settle_to) return;
    s->settling=false;
#ifdef ESP_PLATFORM
    ESP_LOGI("catalog_touch","gesture rendered %u frames in %u ms",
             (unsigned)(esp_gsp_frame_count(s->ui)-s->gesture_frames),
             (unsigned)(now-s->hold_started));
#endif
    if (s->settle_step) {
        if (s->settle_step>0) s->view_offset+=SHELL_APPS_PER_PAGE;
        else s->view_offset-=SHELL_APPS_PER_PAGE;
        s->next_prefetch=0;
        CATALOG_TRACE("page settled",s->settle_step,0,elapsed);
        show_catalog_page(s);
    }
}


static void render_catalog(struct app_shell *s)
{
    unsigned current=catalog_panel(&s->snapshot);
    for (unsigned page=0;page<3;++page) for (unsigned i=0;i<SHELL_APPS_PER_PAGE;++i) {
        const char *id=page==current ? snapshot_slot_id(s,i) :
            page+1==current ? s->snapshot.adjacent_apps[0][i] :
            page==current+1 ? s->snapshot.adjacent_apps[1][i] : "";
        char *bound=s->bound_apps[page][i];
        if (!strcmp(bound,id)) continue;
        const tile_bindings_t *tile=&tiles[page][i];
        bool visible=*id!=0;
        remember(s,esp_gsp_set_visible(s->ui,tile->tile,visible));
        remember(s,esp_gsp_set_visible(s->ui,tile->label,visible));
        if (visible) {
            bool camera=!strcmp(id,"light_camera"),mirror=!strcmp(id,"mirror"),radio=!strcmp(id,"online_radio");
            bool recorder=!strcmp(id,"voice_recorder"),motion=!strcmp(id,"motion_camera");
            remember(s,esp_gsp_set_text(s->ui,tile->text,app_title(id)));
            remember(s,esp_gsp_set_visible(s->ui,tile->camera,camera));
            remember(s,esp_gsp_set_visible(s->ui,tile->mirror,mirror));
            remember(s,esp_gsp_set_visible(s->ui,tile->radio,radio));
            remember(s,esp_gsp_set_visible(s->ui,tile->recorder,recorder));
            remember(s,esp_gsp_set_visible(s->ui,tile->motion,motion));
            remember(s,esp_gsp_set_visible(s->ui,tile->generic,!camera && !mirror && !radio && !recorder && !motion));
        }
        if (s->last_error==ESP_GSP_OK) strcpy(bound,id);
    }
}

static void refresh(esp_gsp_handle_t ui, void *context)
{
    struct app_shell *s=context;
    uint64_t now=s->platform.time_ms(s->platform.context);
    if (s->snapshot.page==SHELL_HOME) animate_catalog(s,now);
    if (s->hold_candidate && s->pressed && !s->hold_consumed && s->platform.manage
            && now-s->hold_started>=650) {
        s->hold_consumed=true;
        select_slot(s,(unsigned)s->held_slot,true);
    }
    if (s->snapshot.page==SHELL_HOME && ((s->pressed && s->horizontal) || s->settling)) return;
    if (s->snapshot.page==SHELL_HOME && s->catalog_ready && s->view_offset!=s->snapshot.app_offset
            && s->platform.prefetch_catalog && now>=s->next_prefetch) {
        s->next_prefetch=now+PAGE_PREFETCH_RETRY_MS;
        s->platform.prefetch_catalog(s->platform.context,s->view_offset);
    }
    if (s->rendered && now<s->next_refresh) return;
    s->next_refresh=now+REFRESH_MS;
    app_shell_snapshot_t *next=&s->next;
    if (!s->platform.read(s->platform.context,next)) {
        s->rendered=false;
        remember(s,gsp_shell_error_text_set_text(ui,"状态不可读取"));
        remember(s,gsp_shell_error_set_visible(ui,true));
        return;
    }
    if (s->rendered && next->revision==s->snapshot.revision && !s->catalog_dirty) return;
    bool catalog_moved=next->app_offset!=s->snapshot.app_offset;
    bool catalog_changed=!s->rendered || catalog_moved
        || next->app_count!=s->snapshot.app_count
        || memcmp(next->apps,s->snapshot.apps,sizeof(next->apps))
        || memcmp(next->adjacent_apps,s->snapshot.adjacent_apps,sizeof(next->adjacent_apps))
        || next->mirror_installed!=s->snapshot.mirror_installed
        || (!next->apps[0][0] && strcmp(next->app_name,s->snapshot.app_name));
    if (!s->rendered || next->page!=s->snapshot.page) {
        s->navigation=(app_navigation_t){0}; s->pressed=false;
        s->hold_candidate=false;
    }
    shell_page_t previous=s->snapshot.page;
    s->snapshot=*next; s->rendered=true; s->last_error=ESP_GSP_OK;
    refresh_connections(s,previous);
    remember(s,gsp_shell_home_set_visible(ui,next->page==SHELL_HOME));
    remember(s,gsp_shell_mirror_set_visible(ui,next->page==SHELL_WAITING && !strcmp(next->app_name,"mirror")));
    remember(s,gsp_shell_foreground_return_set_visible(ui,next->page==SHELL_WAITING && strcmp(next->app_name,"mirror")));
    remember(s,gsp_shell_install_set_visible(ui,next->page==SHELL_INSTALL));
    if (next->page==SHELL_HOTSPOT) {
        bool active=next->connections.wifi.ap_active;
        remember(s,gsp_shell_hotspot_password_set_text(ui,active && next->hotspot_password[0] ? next->hotspot_password : "--"));
        remember(s,gsp_shell_hotspot_status_set_text(ui,next->error!=SHELL_ERROR_NONE
            ? "热点操作失败，请重试" : active ? "热点已开启" : "热点已关闭"));
#ifdef GSP_SHELL_BIND_HOTSPOT_TOGGLE_TEXT
        remember(s,gsp_shell_hotspot_toggle_text_set_text(ui,active ? "关闭热点" : "开启热点"));
        remember(s,gsp_shell_hotspot_connected_hint_set_visible(ui,active));
#endif
    }
#ifdef GSP_SHELL_BIND_HOTSPOT_QR
    bool qr=next->page==SHELL_HOTSPOT && next->connections.wifi.ap_active && next->hotspot_password[0];
    refresh_hotspot_qr(s,qr,next->hotspot_password);
    remember(s,gsp_shell_hotspot_qr_visible_set_visible(ui,qr && s->hotspot_qr_shown));
#endif
    remember(s,gsp_shell_hotspot_set_visible(ui,next->page==SHELL_HOTSPOT));
    remember(s,gsp_shell_manage_set_visible(ui,next->page==SHELL_MANAGE));
    remember(s,gsp_shell_delete_set_visible(ui,next->page==SHELL_DELETE));
    remember(s,gsp_shell_erase_data_set_text(ui,next->erase_data ? "一并删除数据  已开启" : "一并删除数据  已关闭"));
    remember(s,gsp_shell_pending_set_visible(ui,next->page==SHELL_OPENING || next->page==SHELL_STOPPING || next->page==SHELL_DELETING));
    remember(s,gsp_shell_pending_text_set_text(ui,next->page==SHELL_DELETING ? "正在删除" : next->page==SHELL_STOPPING ? "正在退出" : "正在打开"));
    s->catalog_dirty=s->catalog_dirty || catalog_changed;
    unsigned last=next->app_count ? (next->app_count-1)/SHELL_APPS_PER_PAGE*SHELL_APPS_PER_PAGE : 0;
    if (!s->catalog_ready || s->view_offset>last)
        s->view_offset=s->catalog_ready ? last : next->app_offset;
    unsigned window=next->app_offset-catalog_panel(next)*SHELL_APPS_PER_PAGE;
    unsigned distance=s->view_offset>next->app_offset ? s->view_offset-next->app_offset
                                                    : next->app_offset-s->view_offset;
    if (s->catalog_dirty && distance<=SHELL_APPS_PER_PAGE) {
        // Keep the visible panel until a replacement window already includes it.
        render_catalog(s);
        s->catalog_window=window;
        s->catalog_ready=true;
        s->catalog_dirty=s->last_error!=ESP_GSP_OK;
        position_catalog(s,catalog_anchor(s));
    } else if (previous!=next->page && s->catalog_ready) {
        position_catalog(s,catalog_anchor(s));
    }
    const char *name=app_title(next->app_name);
    remember(s,gsp_shell_manage_name_set_text(ui,name));
    show_catalog_page(s);
    remember(s,gsp_shell_empty_set_visible(ui,next->app_count==0));
    char count[32]; snprintf(count,sizeof(count),"%u 个应用",next->app_count);
    remember(s,gsp_shell_app_count_set_text(ui,count));
    remember(s,gsp_shell_connection_set_text(ui,next->connected ? "已连接" : "等待连接"));
    remember(s,gsp_shell_error_set_visible(ui,next->error!=SHELL_ERROR_NONE && next->page<SHELL_SETTINGS));
    const char *error_text=next->error==SHELL_ERROR_HOTSPOT ? "热点开启失败" :
        next->error==SHELL_ERROR_STOP ? "退出尚未完成"
        : next->error==SHELL_ERROR_RUNTIME ? "应用运行异常"
        : next->error==SHELL_ERROR_MANAGE ? "操作未完成，请稍后重试" : "无法启动应用";
    remember(s,gsp_shell_error_text_set_text(ui,error_text));
#ifdef GSP_SHELL_BIND_STATUS_BAR
    refresh_status_bar(s);
#endif
    if (s->last_error!=ESP_GSP_OK) s->rendered=false;
    if (s->platform.applied) s->platform.applied(s->platform.context,next->revision,s->last_error);
}
static void request_home(struct app_shell *s)
{
    if (!s->platform.return_home(s->platform.context)) {
        remember(s,gsp_shell_error_text_set_text(s->ui,"退出尚未完成"));
        remember(s,gsp_shell_error_set_visible(s->ui,true));
    }
}
static void event(esp_gsp_handle_t ui, const esp_gsp_event_t *event, void *context)
{
    struct app_shell *s=context;
    if(connection_event(s,event))return;
    if (s->platform.manage) {
        int action=-1;
        if (gsp_shell_event_is_toggle_hotspot(event) && (s->snapshot.page==SHELL_HOME || s->snapshot.page==SHELL_HOTSPOT)) action=SHELL_HOTSPOT_TOGGLE;
        else if (gsp_shell_event_is_delete_prompt(event) && s->snapshot.page==SHELL_MANAGE) action=SHELL_DELETE_PROMPT;
        else if (gsp_shell_event_is_toggle_data(event) && s->snapshot.page==SHELL_DELETE) action=SHELL_TOGGLE_DATA;
        else if (gsp_shell_event_is_delete_confirm(event) && s->snapshot.page==SHELL_DELETE) action=SHELL_DELETE_CONFIRM;
        if (action>=0) {
            if (!s->platform.manage(s->platform.context,(shell_manage_action_t)action)) {
                remember(s,gsp_shell_error_text_set_text(ui,"操作未完成，请稍后重试"));
                remember(s,gsp_shell_error_set_visible(ui,true));
            }
            return;
        }
    }
    int slot=gsp_shell_event_is_open_mirror(event) ? 0 : gsp_shell_event_is_open_app1(event) ? 1
        : gsp_shell_event_is_open_app2(event) ? 2 : gsp_shell_event_is_open_app3(event) ? 3
        : gsp_shell_event_is_open_app4(event) ? 4 : gsp_shell_event_is_open_app5(event) ? 5 : -1;
    if (slot>=0 && s->snapshot.page==SHELL_HOME) {
        if (s->hold_consumed || s->dragged || s->logged_jump || s->settling) return;
        if (!select_slot(s,(unsigned)slot,false)) {
            remember(s,gsp_shell_error_text_set_text(ui,"无法启动应用"));
            remember(s,gsp_shell_error_set_visible(ui,true));
        }
    } else if (gsp_shell_event_is_return_home(event)) request_home(s);
}
static void pointer(esp_gsp_handle_t ui, int32_t x, int32_t y, bool pressed, void *context)
{
    (void)ui;
    struct app_shell *s=context;
    if (s->platform.touch_changed) s->platform.touch_changed(s->platform.context,pressed);
    if (s->snapshot.page==SHELL_HOME && !s->settling) {
        uint64_t now=s->platform.time_ms(s->platform.context);
        bool valid=x>=0 && x<CATALOG_WIDTH && y>=0 && y<CATALOG_WIDTH;
        if (pressed && !s->pressed) {
            s->touch_x=s->last_touch_x=x; s->touch_y=s->last_touch_y=y;
            s->hold_started=s->last_touch_ms=now;
#ifdef ESP_PLATFORM
            s->gesture_frames=esp_gsp_frame_count(s->ui);
#endif
            s->held_slot=slot_at(x,y);
            s->hold_candidate=valid && s->held_slot>=0 && *slot_id(s,(unsigned)s->held_slot);
            s->hold_consumed=false; s->dragged=!valid;
            s->horizontal_candidate=false; s->horizontal=false; s->drag_dx=0;
            s->jump_pending=false; s->logged_jump=false;
        } else if (s->pressed && !s->hold_consumed) {
            if (pressed) {
                int step_x=valid ? x-s->last_touch_x : 0;
                int step_y=valid ? y-s->last_touch_y : 0;
                uint64_t interval=now-s->last_touch_ms;
                int limit=TOUCH_STEP_BASE+3*(int)(interval<TOUCH_STEP_WINDOW_MS ? interval : TOUCH_STEP_WINDOW_MS);
                if (!valid || abs(step_x)>limit || abs(step_y)>limit) {
                    int continuation=x-s->jump_x;
                    bool recovered=valid && s->jump_pending &&
                        (step_x<0 ? continuation<=-CONFIRM_STEP : continuation>=CONFIRM_STEP) &&
                        abs(continuation)<=limit && abs(y-s->jump_y)<=limit &&
                        abs(step_x)>=2*abs(step_y);
                    if (!recovered) {
                        if (!s->logged_jump) CATALOG_TRACE("discard jump",step_x,step_y,interval);
                        s->logged_jump=true;
                        s->hold_candidate=false;
                        if (valid && (!s->jump_pending || x!=s->jump_x)) {
                            s->jump_x=x;
                            s->jump_y=y;
                        }
                        s->jump_pending=valid;
                        return;
                    }
                    if (!s->dragged && s->touch_y>=CATALOG_TOP && s->touch_y<CATALOG_BOTTOM) {
                        s->dragged=true;
                        s->horizontal_candidate=true;
                        s->horizontal=true;
                    }
                    CATALOG_TRACE("resume drag",step_x,step_y,interval);
                }
                s->jump_pending=false;
                s->last_touch_x=x; s->last_touch_y=y; s->last_touch_ms=now;
                int dx=x-s->touch_x,dy=abs(y-s->touch_y);
                if (!s->dragged && (abs(dx)>=TOUCH_SLOP || dy>=TOUCH_SLOP)) {
                    s->dragged=true;
                    s->hold_candidate=false;
                    s->horizontal_candidate=abs(dx)>=2*dy
                        && s->touch_y>=CATALOG_TOP && s->touch_y<CATALOG_BOTTOM;
                    s->first_dx=dx;
                } else if (s->horizontal_candidate && !s->horizontal) {
                    // A lone displaced sample is not enough to move the desktop.
                    int progress=s->first_dx<0 ? s->first_dx-dx : dx-s->first_dx;
                    s->horizontal=progress>=CONFIRM_STEP && abs(dx)>=2*dy;
                }
                if (s->horizontal) {
                    unsigned panel=view_panel(s);
                    bool available=dx<0 ? s->view_offset+SHELL_APPS_PER_PAGE<s->snapshot.app_count
                                              && panel<2 && s->bound_apps[panel+1][0][0]
                                        : s->view_offset>0 && panel>0 && panel<3
                                              && s->bound_apps[panel-1][0][0];
                    s->drag_dx=available ? dx : 0;
                    // Apply the latest accepted sample before the next render.
                    position_catalog(s,catalog_anchor(s)+s->drag_dx);
                }
            } else if (!pressed) {
                // A displaced release cannot launch the tile or provide swipe travel.
                if (valid && (x || y) &&
                        (abs(x-s->touch_x)>=TOUCH_SLOP || abs(y-s->touch_y)>=TOUCH_SLOP))
                    s->dragged=true;
                if (s->horizontal) {
                    int distance=abs(s->drag_dx);
                    bool flick=now-s->hold_started<=FLICK_MS && distance>=FLICK_DISTANCE;
                    bool advance=distance>=SWIPE_DISTANCE || flick;
                    int step=advance ? (s->drag_dx<0 ? 1 : -1) : 0;
                    if (step || s->catalog_position!=catalog_anchor(s))
                        CATALOG_TRACE(step ? "page swipe" : "short return",s->drag_dx,
                                      s->last_touch_y-s->touch_y,now-s->hold_started);
                    if (step || s->catalog_position!=catalog_anchor(s)) settle_catalog(s,now,step);
                }
            }
            if (!pressed || slot_at(x,y)!=s->held_slot) s->hold_candidate=false;
        }
    } else s->hold_candidate=false;
    if (s->snapshot.page!=SHELL_WAITING) { s->pressed=pressed; return; }
    app_touch_phase_t phase=pressed ? (s->pressed ? APP_TOUCH_MOVE : APP_TOUCH_DOWN) : APP_TOUCH_UP;
    s->pressed=pressed;
    if (app_navigation_touch(&s->navigation,phase,x,y,pressed ? 1 : 0,s->platform.time_ms(s->platform.context)))
        request_home(s);
}
esp_gsp_err_t app_shell_create(esp_gsp_handle_t ui, const app_shell_platform_t *platform,
                              app_shell_handle_t *out)
{
    if (!out) return ESP_GSP_ERR_INVALID_ARG;
    *out=NULL;
    if (!ui || !platform || !platform->open_mirror || !platform->return_home
            || !platform->read || !platform->time_ms) return ESP_GSP_ERR_INVALID_ARG;
    struct app_shell *s=calloc(1,sizeof(*s));
    if (!s) return ESP_GSP_ERR_NO_MEM;
    s->ui=ui; s->platform=*platform; s->catalog_position=-CATALOG_WIDTH;
    refresh(ui,s);
    if (s->last_error!=ESP_GSP_OK) { esp_gsp_err_t err=s->last_error; free(s); return err; }
    esp_gsp_err_t err=esp_gsp_on_event(ui,event,s);
    if (err!=ESP_GSP_OK) { free(s); return err; }
    err=esp_gsp_set_pointer_observer(ui,pointer,s);
    if (err!=ESP_GSP_OK) { *out=s; return err; }
    s->timer=esp_gsp_timer_create(ui,ANIMATION_TICK_MS,refresh,s);
    if (!s->timer) {
        /* Caller must quiesce callback dispatch before destroy. */
        *out=s;
        return ESP_GSP_ERR_NO_MEM;
    }
    *out=s;
    return ESP_GSP_OK;
}
esp_gsp_err_t app_shell_destroy(app_shell_handle_t *handle)
{
    if (!handle) return ESP_GSP_ERR_INVALID_ARG;
    struct app_shell *s=*handle;
    if (!s) return ESP_GSP_OK;
    esp_gsp_err_t err=esp_gsp_set_pointer_observer(s->ui,NULL,NULL);
    if (err!=ESP_GSP_OK) return err;
    err=esp_gsp_on_event(s->ui,NULL,NULL);
    if (err!=ESP_GSP_OK) return err;
    if (s->timer) {
        err=esp_gsp_timer_delete(s->ui,s->timer);
        if (err!=ESP_GSP_OK) return err;
    }
    free(s); *handle=NULL;
    return ESP_GSP_OK;
}

esp_gsp_err_t app_shell_hide_foreground(esp_gsp_handle_t ui)
{
    esp_gsp_err_t result=gsp_shell_mirror_set_visible(ui,false);
    if(result==ESP_GSP_OK)result=gsp_shell_video_visible_set_visible(ui,false);
    if(result==ESP_GSP_OK)result=gsp_shell_foreground_return_set_visible(ui,false);
#ifdef GSP_SHELL_BIND_STATUS_BAR
    if(result==ESP_GSP_OK)result=gsp_shell_status_bar_set_visible(ui,false);
#endif
    return result;
}
