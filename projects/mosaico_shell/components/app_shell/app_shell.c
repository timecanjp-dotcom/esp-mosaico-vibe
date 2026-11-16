#include "app_shell.h"
#include "app_navigation.h"
#define GSP_BUNDLE_ENABLE_RAW_IDS
#include "bundle_gsp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct app_shell {
    esp_gsp_handle_t ui;
    app_shell_platform_t platform;
    app_shell_snapshot_t snapshot,next;
    size_t masked_length;
    char password[64],password_mask[96];
    app_navigation_t navigation;
    void *timer;
    bool rendered, pressed;
    bool hold_candidate,hold_consumed;
    uint64_t hold_started;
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
static bool connection_request(struct app_shell *s,shell_connection_action_t action,const char *argument)
{
    bool queued=s->platform.connection_action && s->platform.connection_action(s->platform.context,action,argument ? argument : "");
    if(!queued) {
        remember(s,gsp_shell_wifi_status_set_text(s->ui,"操作未完成，请稍后重试"));
        remember(s,gsp_shell_bt_status_set_text(s->ui,"设备操作失败"));
    }
    return queued;
}
static void refresh_connections(struct app_shell *s,shell_page_t previous)
{
    esp_gsp_handle_t ui=s->ui;const app_shell_snapshot_t *next=&s->snapshot;
    const mosaico_wifi_snapshot_t *w=&next->connections.wifi;
    const mosaico_bt_snapshot_t *b=&next->connections.bluetooth;
    remember(s,gsp_shell_settings_set_visible(ui,next->page==SHELL_SETTINGS));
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
    remember(s,gsp_shell_bt_status_set_text(ui,bt));
    remember(s,gsp_shell_bt_selected_set_text(ui,next->selected_peer));
    const uint16_t bt_rows[]={GSP_SHELL_BIND_BT_ROW0,GSP_SHELL_BIND_BT_ROW1,GSP_SHELL_BIND_BT_ROW2};
    const uint16_t bt_names[]={GSP_SHELL_BIND_BT_NAME0,GSP_SHELL_BIND_BT_NAME1,GSP_SHELL_BIND_BT_NAME2};
    for(unsigned i=0;i<3;++i) {
        remember(s,esp_gsp_set_visible(ui,bt_rows[i],i<b->count));
        if(i<b->count)remember(s,esp_gsp_set_text(ui,bt_names[i],b->bonded[i]));
    }
}
static bool connection_event(struct app_shell *s,const esp_gsp_event_t *event)
{
    if(!s->platform.connection_action)return false;
    shell_page_t page=s->snapshot.page;int action=-1;const char *arg="";
    if(gsp_shell_event_is_open_settings(event) && page==SHELL_HOME)action=CONN_SETTINGS;
    else if(gsp_shell_event_is_open_wifi(event) && page==SHELL_SETTINGS)action=CONN_WIFI;
    else if(gsp_shell_event_is_open_bluetooth(event) && page==SHELL_SETTINGS)action=CONN_BLUETOOTH;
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
        if(gsp_shell_event_is_bt_toggle(event))action=CONN_BT_TOGGLE;
        else if(gsp_shell_event_is_bt_advertise(event))action=CONN_BT_ADVERTISE;
        else {
            int index=gsp_shell_event_is_bt_pick0(event) ? 0 : gsp_shell_event_is_bt_pick1(event) ? 1 : gsp_shell_event_is_bt_pick2(event) ? 2 : -1;
            if(index>=0 && (unsigned)index<s->snapshot.connections.bluetooth.count) {
                action=CONN_BT_SELECT;arg=s->snapshot.connections.bluetooth.bonded[index];
            }
        }
    } else if(page==SHELL_BT_DEVICE) {
        if(gsp_shell_event_is_bt_disconnect(event))action=CONN_BT_DISCONNECT;
        else if(gsp_shell_event_is_bt_forget_prompt(event))action=CONN_BT_FORGET_PROMPT;
    } else if(page==SHELL_BT_FORGET && gsp_shell_event_is_bt_forget_confirm(event))action=CONN_BT_FORGET_CONFIRM;
    if(action<0)return false;
    connection_request(s,(shell_connection_action_t)action,arg);return true;
}
static void refresh(esp_gsp_handle_t ui, void *context)
{
    struct app_shell *s=context;
    if (s->hold_candidate && s->pressed && !s->hold_consumed && s->platform.manage
            && s->platform.time_ms(s->platform.context)-s->hold_started>=650) {
        s->hold_consumed=true;
        s->platform.manage(s->platform.context,SHELL_EDIT_APPS);
    }
    app_shell_snapshot_t *next=&s->next;
    if (!s->platform.read(s->platform.context,next)) {
        s->rendered=false;
        remember(s,gsp_shell_error_text_set_text(ui,"状态不可读取"));
        remember(s,gsp_shell_error_set_visible(ui,true));
        return;
    }
    if (s->rendered && next->revision==s->snapshot.revision) return;
    if (!s->rendered || next->page!=s->snapshot.page) {
        s->navigation=(app_navigation_t){0}; s->pressed=false;
    }
    shell_page_t previous=s->snapshot.page;
    s->snapshot=*next; s->rendered=true; s->last_error=ESP_GSP_OK;
    refresh_connections(s,previous);
    remember(s,gsp_shell_home_set_visible(ui,next->page==SHELL_HOME));
    remember(s,gsp_shell_mirror_set_visible(ui,next->page==SHELL_WAITING));
    remember(s,gsp_shell_install_set_visible(ui,next->page==SHELL_INSTALL));
    remember(s,gsp_shell_manage_set_visible(ui,next->page==SHELL_MANAGE));
    remember(s,gsp_shell_delete_set_visible(ui,next->page==SHELL_DELETE));
    remember(s,gsp_shell_erase_data_set_text(ui,next->erase_data ? "☑  一并删除数据" : "□  一并删除数据"));
    remember(s,gsp_shell_pending_set_visible(ui,next->page==SHELL_OPENING || next->page==SHELL_STOPPING || next->page==SHELL_DELETING));
    remember(s,gsp_shell_pending_text_set_text(ui,next->page==SHELL_DELETING ? "正在删除" : next->page==SHELL_STOPPING ? "正在退出" : "正在打开"));
    remember(s,gsp_shell_mirror_installed_set_visible(ui,next->mirror_installed));
    remember(s,gsp_shell_mirror_name_set_visible(ui,next->mirror_installed));
    const char *name=!next->app_name[0] || !strcmp(next->app_name,"mirror") ? "映屏" : !strcmp(next->app_name,"light_camera") ? "光影相机" : next->app_name;
    remember(s,gsp_shell_selected_name_set_text(ui,name));
    remember(s,gsp_shell_manage_name_set_text(ui,name));
    remember(s,gsp_shell_next_app_set_visible(ui,next->page==SHELL_HOME && next->app_count>1));
    remember(s,gsp_shell_empty_set_visible(ui,next->app_count==0));
    char count[32]; snprintf(count,sizeof(count),"%u 个应用",next->app_count);
    remember(s,gsp_shell_app_count_set_text(ui,count));
    remember(s,gsp_shell_connection_set_text(ui,next->connected ? "已连接" : "等待连接"));
    remember(s,gsp_shell_error_set_visible(ui,next->error!=SHELL_ERROR_NONE && next->page<SHELL_SETTINGS));
    const char *error_text=next->error==SHELL_ERROR_STOP ? "退出尚未完成"
        : next->error==SHELL_ERROR_RUNTIME ? "应用运行异常"
        : next->error==SHELL_ERROR_MANAGE ? "操作未完成，请稍后重试" : "无法启动应用";
    remember(s,gsp_shell_error_text_set_text(ui,error_text));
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
    if (s->snapshot.page==SHELL_WAITING && s->platform.app_action) {
        uint32_t action=gsp_shell_event_is_camera_shutter(event) ? MOSAICO_ACTION_SHUTTER
            : gsp_shell_event_is_camera_filter_next(event) ? MOSAICO_ACTION_FILTER
            : gsp_shell_event_is_camera_previous(event) ? MOSAICO_ACTION_PREVIOUS
            : gsp_shell_event_is_camera_share(event) ? MOSAICO_ACTION_SHARE : 0;
        if (action) { s->platform.app_action(s->platform.context,action);return; }
    }
    if (s->platform.manage) {
        int action=-1;
        if (gsp_shell_event_is_add_app(event) && s->snapshot.page==SHELL_HOME) action=SHELL_ADD_APP;
        else if (gsp_shell_event_is_next_app(event) && s->snapshot.page==SHELL_HOME) action=SHELL_NEXT_APP;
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
    if (gsp_shell_event_is_open_mirror(event) && s->snapshot.page==SHELL_HOME) {
        if (s->hold_consumed) return;
        if (!s->platform.open_mirror(s->platform.context)) {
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
    if (s->snapshot.page==SHELL_HOME) {
        if (pressed && !s->pressed) {
            s->hold_started=s->platform.time_ms(s->platform.context);
            s->hold_candidate=s->snapshot.mirror_installed && x>=36 && x<=124 && y>=142 && y<=230;
            s->hold_consumed=false;
        } else if (pressed && (x<24 || x>136 || y<130 || y>242)) s->hold_candidate=false;
        if (!pressed) s->hold_candidate=false;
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
    s->ui=ui; s->platform=*platform;
    refresh(ui,s);
    if (s->last_error!=ESP_GSP_OK) { esp_gsp_err_t err=s->last_error; free(s); return err; }
    esp_gsp_err_t err=esp_gsp_on_event(ui,event,s);
    if (err!=ESP_GSP_OK) { free(s); return err; }
    err=esp_gsp_set_pointer_observer(ui,pointer,s);
    if (err!=ESP_GSP_OK) { *out=s; return err; }
    s->timer=esp_gsp_timer_create(ui,50,refresh,s);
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

esp_gsp_err_t app_shell_camera_view(esp_gsp_handle_t ui,const mosaico_camera_view *v)
{
    static const char *filters[]={"原色","黑白","暖色","冷色","复古"};
    static const char *messages[]={"准备拍照","照片已保存","空间不足","写入失败","未检测到摄像头 请检查左侧模块","传输未开启 请重试"};
    if (!ui || !v || v->filter>=5 || v->message>=6) return ESP_GSP_ERR_INVALID_ARG;
    esp_gsp_err_t result=gsp_shell_camera_filter_set_text(ui,filters[v->filter]);
    if (result==ESP_GSP_OK) result=gsp_shell_camera_status_set_text(ui,messages[v->message]);
    if (result==ESP_GSP_OK) result=gsp_shell_camera_controls_set_visible(ui,true);
    if (result==ESP_GSP_OK) result=gsp_shell_video_visible_set_visible(ui,true);
    return result;
}
esp_gsp_err_t app_shell_camera_hide(esp_gsp_handle_t ui)
{
    if (app_shell_photo_share_hide(ui)!=ESP_GSP_OK) return ESP_GSP_ERR_INVALID_ARG;
    return gsp_shell_camera_controls_set_visible(ui,false);
}

esp_gsp_err_t app_shell_photo_share_view(esp_gsp_handle_t ui,const mosaico_photo_share_view *v)
{
    static const char *states[]={"连接下方热点 再扫码","正在连接 请稍候","手机切回同一 Wi-Fi 再扫码","连接失败 可继续用热点下载"};
    if (!v || v->state>=4) return ESP_GSP_ERR_INVALID_ARG;
    esp_gsp_err_t result=gsp_shell_share_status_set_text(ui,states[v->state]);
    if (result==ESP_GSP_OK) result=gsp_shell_share_ssid_set_text(ui,v->ssid);
    if (result==ESP_GSP_OK) result=gsp_shell_share_password_set_text(ui,v->password);
    if (result==ESP_GSP_OK) result=gsp_shell_share_address_set_text(ui,v->address);
    if (result==ESP_GSP_OK) result=gsp_shell_camera_controls_set_visible(ui,true);
    if (result==ESP_GSP_OK) result=gsp_shell_video_visible_set_visible(ui,true);
    if (result==ESP_GSP_OK) result=gsp_shell_photo_share_panel_set_visible(ui,true);
    return result;
}
esp_gsp_err_t app_shell_photo_share_hide(esp_gsp_handle_t ui)
{
    return gsp_shell_photo_share_panel_set_visible(ui,false);
}
