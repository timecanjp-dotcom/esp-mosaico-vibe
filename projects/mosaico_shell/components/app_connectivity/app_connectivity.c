#include "connection_internal.h"
#include "app_shutter.h"
#include "esp_netif_sntp.h"
#include "esp_log.h"
#include "mosaico_hotspot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void changed(app_connectivity_t *s)
{
    ++s->snapshot.wifi.revision;
}
void connection_wifi_error(app_connectivity_t *s,esp_err_t error)
{
    s->snapshot.wifi.error=error;s->snapshot.wifi.state=MOSAICO_WIFI_FAILED;changed(s);
}
static int save_flag(app_connectivity_t *s,const char *key,bool value)
{
    if (!s->have_nvs) return ESP_ERR_INVALID_STATE;
    esp_err_t error=nvs_set_u8(s->nvs,key,value ? 1 : 0);
    return error==ESP_OK ? nvs_commit(s->nvs) : error;
}
static void event(void *context,esp_event_base_t base,int32_t id,void *data)
{
    app_connectivity_t *s=context;
    if (!((base==WIFI_EVENT && (id==WIFI_EVENT_STA_DISCONNECTED || id==WIFI_EVENT_STA_CONNECTED ||
            id==WIFI_EVENT_SCAN_DONE)) || (base==IP_EVENT && id==IP_EVENT_STA_GOT_IP))) return;
    if (base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED && data)
        atomic_store(&s->disconnect_reason,((wifi_event_sta_disconnected_t *)data)->reason);
    atomic_fetch_or(&s->events,base==WIFI_EVENT && id==WIFI_EVENT_SCAN_DONE
        ? CONNECTION_EVENT_SCAN : CONNECTION_EVENT_WIFI);
}
static esp_err_t initialize_radio(app_connectivity_t *s)
{
    if (s->initialized) return s->storage_ready ? ESP_OK : ESP_ERR_INVALID_STATE;
    s->init_config=(wifi_init_config_t)WIFI_INIT_CONFIG_DEFAULT();
    s->init_config.static_rx_buf_num=6;s->init_config.dynamic_rx_buf_num=16;
    s->init_config.dynamic_tx_buf_num=16;s->init_config.rx_ba_win=6;
    esp_err_t error=esp_wifi_init(&s->init_config);
    if (error!=ESP_OK) return error;
    error=esp_wifi_set_storage(WIFI_STORAGE_RAM);
    /* Seed a secured AP config while stopped, before any APSTA transition can
     * start advertising. Never briefly publish the driver's default open AP. */
    memset(&s->ap_config,0,sizeof(s->ap_config));
    memcpy(s->ap_config.ap.password,MOSAICO_HOTSPOT_PASSWORD,sizeof(MOSAICO_HOTSPOT_PASSWORD));
    if(error==ESP_OK)error=esp_wifi_set_mode(WIFI_MODE_APSTA);
    memcpy(s->ap_config.ap.ssid,MOSAICO_HOTSPOT_SSID,sizeof(MOSAICO_HOTSPOT_SSID));
    s->ap_config.ap.ssid_len=sizeof(MOSAICO_HOTSPOT_SSID)-1;
    s->ap_config.ap.max_connection=1;s->ap_config.ap.channel=MOSAICO_HOTSPOT_CHANNEL;
    s->ap_config.ap.authmode=WIFI_AUTH_WPA2_PSK;s->ap_config.ap.pmf_cfg.capable=true;
    if(error==ESP_OK)error=esp_wifi_set_config(WIFI_IF_AP,&s->ap_config);
    s->storage_ready=error==ESP_OK;
    s->initialized=s->storage_ready;
    if(error!=ESP_OK) (void)esp_wifi_deinit();
    return error;
}
static esp_err_t mode(app_connectivity_t *s)
{
    if(!s->initialized && !s->sta_enabled && !s->ap_leased)return ESP_OK;
    esp_err_t error=initialize_radio(s);
    if (error!=ESP_OK) return error;
    bool station=s->sta_enabled && !s->suspended;
    if (!station && !s->ap_leased) {
        if (s->started) {
            error=esp_wifi_stop();
            if (error==ESP_OK) s->started=false;
        }
        return error;
    }
    error=esp_wifi_set_mode(s->ap_leased ? (station ? WIFI_MODE_APSTA : WIFI_MODE_AP) : WIFI_MODE_STA);
    if (error!=ESP_OK) return error;
    if (!s->started) {
        error=esp_wifi_start();if(error==ESP_OK)s->started=true;
    }
    if (error==ESP_OK) error=esp_wifi_set_ps(WIFI_PS_NONE);
    return error;
}
static void begin_connect(app_connectivity_t *s)
{
    if (!s->sta_enabled || s->suspended || s->user_disconnected || s->connecting) return;
    const char *ssid=s->save_candidate ? s->candidate_ssid : s->saved_ssid;
    const char *password=s->save_candidate ? s->candidate_password : s->saved_password;
    if (!*ssid) return;
    if(s->save_candidate && !s->candidate_attempted && s->initialized &&
            esp_wifi_sta_get_ap_info(&s->current_ap)==ESP_OK) {
        (void)esp_wifi_disconnect();s->retry_ms=s->now_ms+500;return;
    }
    esp_err_t error=mode(s);
    if (error==ESP_OK) {
        memset(&s->sta_config,0,sizeof(s->sta_config));
        memcpy(s->sta_config.sta.ssid,ssid,strlen(ssid));
        memcpy(s->sta_config.sta.password,password,strlen(password));
        s->sta_config.sta.threshold.authmode=*password ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
        s->sta_config.sta.pmf_cfg.capable=true;
        error=esp_wifi_set_config(WIFI_IF_STA,&s->sta_config);
    }
    atomic_store(&s->disconnect_reason,0);
    if (error==ESP_OK) error=esp_wifi_connect();
    if (error!=ESP_OK) { connection_wifi_error(s,error);s->retry_ms=s->now_ms+30000;return; }
    if(s->save_candidate)s->candidate_attempted=true;
    s->connecting=true;s->connect_deadline=s->now_ms+15000;
    s->snapshot.wifi.state=MOSAICO_WIFI_CONNECTING;
    s->snapshot.wifi.error=0;strcpy(s->snapshot.wifi.ssid,ssid);changed(s);
}
static void sync_link(app_connectivity_t *s)
{
    if(!s->sta_enabled || s->user_disconnected || s->suspended) {
        s->snapshot.wifi.state=s->sta_enabled ? MOSAICO_WIFI_IDLE : MOSAICO_WIFI_OFF;
        s->snapshot.wifi.ip[0]=s->snapshot.wifi.ssid[0]=0;changed(s);return;
    }
    esp_netif_ip_info_t ip={0};
    bool associated=s->initialized && s->started &&
        esp_wifi_sta_get_ap_info(&s->current_ap)==ESP_OK;
    if (associated) (void)esp_netif_get_ip_info(s->sta,&ip);
    if (associated && ip.ip.addr) {
        if(s->save_candidate && (!s->candidate_attempted ||
                strncmp((const char *)s->current_ap.ssid,s->candidate_ssid,32))) {
            s->snapshot.wifi.state=MOSAICO_WIFI_CONNECTING;changed(s);return;
        }
        /* Phone's existing receiver URL is fixed at 192.168.4.1. Prefer the
         * active viewfinder over a conflicting upstream subnet. */
        if (s->ap_leased && (ip.ip.addr & ip.netmask.addr)==(ESP_IP4TOADDR(192,168,4,1) & ip.netmask.addr)) {
            s->suspended=true;s->snapshot.wifi.suspended=true;
            (void)esp_wifi_disconnect();(void)mode(s);return;
        }
        s->connecting=false;s->failures=0;
        s->snapshot.wifi.state=MOSAICO_WIFI_IP_READY;s->snapshot.wifi.error=0;
        memcpy(s->snapshot.wifi.ssid,s->current_ap.ssid,32);s->snapshot.wifi.ssid[32]=0;
        snprintf(s->snapshot.wifi.ip,sizeof(s->snapshot.wifi.ip),IPSTR,IP2STR(&ip.ip));
        if (s->save_candidate && !strcmp(s->snapshot.wifi.ssid,s->candidate_ssid)) {
            memset(&s->profile,0,sizeof(s->profile));s->profile.version=1;
            strcpy(s->profile.ssid,s->candidate_ssid);strcpy(s->profile.password,s->candidate_password);
            esp_err_t error=nvs_set_blob(s->nvs,"profile",&s->profile,sizeof(s->profile));
            if(error==ESP_OK)error=nvs_commit(s->nvs);
            if(error==ESP_OK) {
                strcpy(s->saved_ssid,s->candidate_ssid);strcpy(s->saved_password,s->candidate_password);
                s->have_profile=true;s->save_candidate=false;
                memset(s->candidate_password,0,sizeof(s->candidate_password));
            } else s->snapshot.wifi.error=error;
        }
        if (!s->sntp_started) {
            esp_sntp_config_t config=ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
            esp_err_t error=esp_netif_sntp_init(&config);
            s->sntp_started=error==ESP_OK || error==ESP_ERR_INVALID_STATE;
        }
        changed(s);return;
    }
    s->snapshot.wifi.ip[0]=0;
    if (!s->sta_enabled) s->snapshot.wifi.state=MOSAICO_WIFI_OFF;
    else if (s->connecting && !associated) {
        int reason=atomic_exchange(&s->disconnect_reason,0);
        if(!reason)return; /* STA start/association without DHCP is not failure. */
        s->connecting=false;
        s->snapshot.wifi.state=MOSAICO_WIFI_FAILED;s->snapshot.wifi.error=reason;
        ++s->failures;
        if ((reason==WIFI_REASON_AUTH_FAIL || reason==WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT) && s->failures>=2)
            s->user_disconnected=true;
        s->retry_ms=s->now_ms+(s->failures<4 ? (1000u<<s->failures) : 30000u);
    } else if (!s->connecting) {
        s->snapshot.wifi.state=s->user_disconnected ? MOSAICO_WIFI_IDLE : MOSAICO_WIFI_CONNECTING;
        s->retry_ms=s->now_ms+2000;
    }
    changed(s);
}
static void scan_result(app_connectivity_t *s)
{
    uint16_t count=MOSAICO_WIFI_NETWORKS;
    esp_err_t error=esp_wifi_scan_get_ap_records(&count,s->records);
    s->snapshot.wifi.scanning=false;s->snapshot.wifi.count=0;
    if(error!=ESP_OK) { connection_wifi_error(s,error);return; }
    for(unsigned i=0;i<count;++i) {
        if(!s->records[i].ssid[0])continue;
        bool duplicate=false;
        for(unsigned j=0;j<s->snapshot.wifi.count;++j)
            if(!strncmp(s->snapshot.wifi.networks[j].ssid,(const char*)s->records[i].ssid,32))duplicate=true;
        if(duplicate)continue;
        mosaico_wifi_network_t *n=&s->snapshot.wifi.networks[s->snapshot.wifi.count++];
        memcpy(n->ssid,s->records[i].ssid,32);n->ssid[32]=0;n->rssi=s->records[i].rssi;
        n->secure=s->records[i].authmode!=WIFI_AUTH_OPEN;
    }
    changed(s);
}
static bool ready(const app_connectivity_t *s) {return s && s->services.abi==MOSAICO_SYSTEM_ABI;}
static void cancel_scan(app_connectivity_t *s)
{
    if(!s->snapshot.wifi.scanning)return;
    (void)esp_wifi_scan_stop();(void)esp_wifi_clear_ap_list();
    s->snapshot.wifi.scanning=false;s->snapshot.wifi.count=0;changed(s);
}
static int read_connections(void *context,mosaico_connection_snapshot_t *out)
{
    if (!out) return MOSAICO_ERROR;
    app_connectivity_snapshot(context,out);return MOSAICO_OK;
}
esp_err_t app_connectivity_start(app_connectivity_t **out)
{
    if(!out)return ESP_ERR_INVALID_ARG;
    *out=NULL;
    app_connectivity_t *s=calloc(1,sizeof(*s));if(!s)return ESP_ERR_NO_MEM;
    s->lock=(portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    atomic_init(&s->events,0);atomic_init(&s->disconnect_reason,0);
    esp_err_t error=nvs_open("mos_connect",NVS_READWRITE,&s->nvs);
    if(error!=ESP_OK) {free(s);return error;}s->have_nvs=true;
    uint8_t enabled=1,bluetooth=1;
    (void)nvs_get_u8(s->nvs,"wifi_on",&enabled);(void)nvs_get_u8(s->nvs,"bt_on",&bluetooth);
    size_t length=sizeof(s->profile);
    error=nvs_get_blob(s->nvs,"profile",&s->profile,&length);
    if(error==ESP_OK && length==sizeof(s->profile) && s->profile.version==1 &&
            memchr(s->profile.ssid,0,sizeof(s->profile.ssid)) &&
            memchr(s->profile.password,0,sizeof(s->profile.password))) {
        strcpy(s->saved_ssid,s->profile.ssid);strcpy(s->saved_password,s->profile.password);
    }
    s->have_profile=*s->saved_ssid;s->sta_enabled=enabled!=0;s->bt_saved=bluetooth!=0;
    s->snapshot.wifi.enabled=s->sta_enabled;s->snapshot.wifi.configured=s->have_profile;
    s->snapshot.wifi.state=enabled ? MOSAICO_WIFI_IDLE : MOSAICO_WIFI_OFF;
    s->snapshot.wifi.revision=1;
    error=esp_netif_init();
    if(error==ESP_OK) {
        error=esp_event_loop_create_default();if(error==ESP_ERR_INVALID_STATE)error=ESP_OK;
    }
    if(error!=ESP_OK) { nvs_close(s->nvs);free(s);return error; }
    /* Network objects and registered callbacks are resident. Failed partial
     * startup retains their context until reboot; never leave dangling hooks. */
    *out=s;
    s->sta=esp_netif_create_default_wifi_sta();s->ap=esp_netif_create_default_wifi_ap();
    if(!s->sta || !s->ap)return ESP_ERR_NO_MEM;
    error=esp_event_handler_instance_register(WIFI_EVENT,ESP_EVENT_ANY_ID,event,s,&s->wifi_events);
    if(error==ESP_OK)error=esp_event_handler_instance_register(IP_EVENT,IP_EVENT_STA_GOT_IP,event,s,&s->ip_events);
    if(error!=ESP_OK)return error;
    s->services=(mosaico_system_v1){.abi=1,.size=sizeof(s->services),.context=s,
        .connections=read_connections,.http_start=connection_http_start,
        .http_read=connection_http_read,.http_finish=connection_http_finish};
    error=app_shutter_system_start(bluetooth!=0);
    if(error!=ESP_OK)ESP_LOGW("connectivity","Bluetooth unavailable: %s",esp_err_to_name(error));
    return ESP_OK;
}
void app_connectivity_poll(app_connectivity_t *s,uint64_t now)
{
    if(!ready(s))return;
    s->now_ms=now;
    unsigned events=atomic_exchange(&s->events,0);
    if((events&CONNECTION_EVENT_SCAN) && s->snapshot.wifi.scanning)scan_result(s);
    if(s->snapshot.wifi.scanning && now>=s->scan_deadline) {cancel_scan(s);connection_wifi_error(s,ESP_ERR_TIMEOUT);}
    if(events&CONNECTION_EVENT_WIFI)sync_link(s);
    if(s->connecting && now>=s->connect_deadline) {
        (void)esp_wifi_disconnect();s->connecting=false;
        connection_wifi_error(s,ESP_ERR_TIMEOUT);s->retry_ms=now+30000;
    }
    if(!s->connecting && s->snapshot.wifi.state!=MOSAICO_WIFI_IP_READY && now>=s->retry_ms
            && !s->snapshot.wifi.scanning && (s->have_profile || s->save_candidate))begin_connect(s);
    app_shutter_system_status_t bt;
    app_shutter_system_status(&bt);
    s->pairing_code_plus_one=bt.pairing_code_plus_one;
    mosaico_bt_snapshot_t *view=&s->snapshot.bluetooth;
    view->available=bt.available;view->enabled=bt.enabled;view->connected=bt.connected;
    view->encrypted=bt.encrypted;view->pending=bt.pending;view->advertising=bt.advertising;
    view->count=bt.count;view->error=bt.error;
    memcpy(view->name,bt.name,sizeof(view->name));memcpy(view->peer,bt.peer,sizeof(view->peer));
    memcpy(view->bonded,bt.bonded,sizeof(view->bonded));
    if(memcmp(&s->bt_previous,&s->snapshot.bluetooth,sizeof(s->bt_previous))) {
        s->bt_previous=s->snapshot.bluetooth;changed(s);
    }
    if(s->snapshot.bluetooth.available && !s->snapshot.bluetooth.pending &&
            s->snapshot.bluetooth.error==0 && s->bt_saved!=s->snapshot.bluetooth.enabled) {
        if(save_flag(s,"bt_on",s->snapshot.bluetooth.enabled)==ESP_OK)s->bt_saved=s->snapshot.bluetooth.enabled;
    }
    s->snapshot.wifi.configured=s->have_profile;
}
uint32_t app_connectivity_pairing_code_plus_one(const app_connectivity_t *s)
{
    return s ? s->pairing_code_plus_one : 0;
}
esp_err_t app_connectivity_bt_confirm(uint32_t code_plus_one)
{
    return app_shutter_confirm_numeric_code(code_plus_one);
}
void app_connectivity_bt_pairing_status(uint8_t status[3])
{
    app_shutter_system_status_t bt;
    app_shutter_system_status(&bt);
    status[0]=bt.pairing_code_plus_one!=0;
    status[1]=bt.numeric_reply;
    status[2]=bt.auth_result;
}
void app_connectivity_snapshot(app_connectivity_t *s,mosaico_connection_snapshot_t *out)
{
    if(!out)return;
    if(!ready(s)) { memset(out,0,sizeof(*out));out->wifi.state=MOSAICO_WIFI_FAILED;out->wifi.error=ESP_ERR_INVALID_STATE;return; }
    /* Only owner-task callers. The desktop copies this into its own locked UI
     * snapshot; no driver callback mutates this structure. */
    *out=s->snapshot;
}
esp_err_t app_connectivity_wifi_enabled(app_connectivity_t *s,bool enabled)
{
    if(!ready(s))return ESP_ERR_INVALID_STATE;
    esp_err_t error=save_flag(s,"wifi_on",enabled);if(error!=ESP_OK)return error;
    s->sta_enabled=enabled;s->snapshot.wifi.enabled=enabled;s->user_disconnected=false;
    s->connecting=false;s->failures=0;s->retry_ms=0;
    if(!enabled)cancel_scan(s);
    if(!enabled && s->initialized)(void)esp_wifi_disconnect();
    error=mode(s);
    s->snapshot.wifi.state=enabled ? MOSAICO_WIFI_IDLE : MOSAICO_WIFI_OFF;
    s->snapshot.wifi.ip[0]=s->snapshot.wifi.ssid[0]=0;s->snapshot.wifi.error=error;changed(s);return error;
}
esp_err_t app_connectivity_scan(app_connectivity_t *s)
{
    if(!ready(s) || !s->sta_enabled || s->ap_leased || s->connecting || s->snapshot.wifi.scanning)return ESP_ERR_INVALID_STATE;
    esp_err_t error=mode(s);
    if(error==ESP_OK)error=esp_wifi_scan_start(NULL,false);
    if(error==ESP_OK) {s->snapshot.wifi.scanning=true;s->scan_deadline=s->now_ms+15000;}
    else s->snapshot.wifi.error=error;
    changed(s);return error;
}
esp_err_t app_connectivity_join(app_connectivity_t *s,const char *ssid,const char *password)
{
    if(!ready(s) || !s->sta_enabled || s->ap_leased || s->snapshot.wifi.scanning || !ssid || !*ssid || strlen(ssid)>32 || !password || strlen(password)>63)
        return ESP_ERR_INVALID_ARG;
    mosaico_wifi_network_t *network=NULL;
    for(unsigned i=0;i<s->snapshot.wifi.count;++i)
        if(!strcmp(ssid,s->snapshot.wifi.networks[i].ssid))network=&s->snapshot.wifi.networks[i];
    if(!network)return ESP_ERR_INVALID_ARG;
    if(network->secure && strlen(password)<8)return ESP_ERR_INVALID_ARG;
    strcpy(s->candidate_ssid,network->ssid);strcpy(s->candidate_password,password);
    s->save_candidate=true;s->candidate_attempted=false;s->user_disconnected=false;s->failures=0;
    if(s->initialized)(void)esp_wifi_disconnect();
    s->connecting=false;s->snapshot.wifi.ip[0]=0;s->snapshot.wifi.state=MOSAICO_WIFI_CONNECTING;
    /* Defer until the old association/disconnect callbacks have drained. */
    s->retry_ms=s->now_ms+500;changed(s);return ESP_OK;
}
esp_err_t app_connectivity_disconnect(app_connectivity_t *s)
{
    if(!ready(s))return ESP_ERR_INVALID_STATE;
    s->user_disconnected=true;s->connecting=false;s->save_candidate=false;
    memset(s->candidate_password,0,sizeof(s->candidate_password));
    esp_err_t error=s->initialized ? esp_wifi_disconnect() : ESP_OK;
    if(error==ESP_ERR_WIFI_NOT_CONNECT || error==ESP_ERR_WIFI_NOT_STARTED || error==ESP_ERR_WIFI_NOT_INIT)error=ESP_OK;
    s->snapshot.wifi.state=s->sta_enabled ? MOSAICO_WIFI_IDLE : MOSAICO_WIFI_OFF;
    s->snapshot.wifi.ip[0]=s->snapshot.wifi.ssid[0]=0;s->snapshot.wifi.error=error;changed(s);return error;
}
esp_err_t app_connectivity_forget(app_connectivity_t *s)
{
    if(!ready(s))return ESP_ERR_INVALID_STATE;
    esp_err_t error=app_connectivity_disconnect(s);if(error!=ESP_OK)return error;
    error=nvs_erase_key(s->nvs,"profile");if(error==ESP_ERR_NVS_NOT_FOUND)error=ESP_OK;
    if(error==ESP_OK)error=nvs_commit(s->nvs);
    if(error==ESP_OK) {s->have_profile=false;s->saved_ssid[0]=0;memset(s->saved_password,0,sizeof(s->saved_password));}
    changed(s);return error;
}
esp_err_t app_connectivity_ap_acquire(app_connectivity_t *s)
{
    if(!ready(s))return ESP_ERR_INVALID_STATE;
    if(s->ap_leased && s->snapshot.wifi.ap_active)return ESP_OK;
    s->ap_leased=true;
    esp_err_t error=mode(s);
    s->snapshot.wifi.ap_active=error==ESP_OK;s->snapshot.wifi.suspended=s->suspended;
    if(error!=ESP_OK) {s->ap_leased=false;(void)mode(s);}
    else sync_link(s);
    changed(s);return error;
}
esp_err_t app_connectivity_ap_release(app_connectivity_t *s)
{
    if(!ready(s))return ESP_ERR_INVALID_STATE;
    if(!s->ap_leased)return ESP_OK;
    bool suspended=s->suspended;
    s->ap_leased=false;s->suspended=false;s->snapshot.wifi.ap_active=false;s->snapshot.wifi.suspended=false;
    if(s->snapshot.wifi.state!=MOSAICO_WIFI_IP_READY)s->snapshot.wifi.state=s->sta_enabled ? MOSAICO_WIFI_IDLE : MOSAICO_WIFI_OFF;
    s->retry_ms=s->now_ms+500;
    esp_err_t error=s->started ? mode(s) : ESP_OK;
    if(error!=ESP_OK) {
        s->ap_leased=true;s->suspended=suspended;
        s->snapshot.wifi.ap_active=true;s->snapshot.wifi.suspended=suspended;
    }
    changed(s);return error;
}
bool app_connectivity_ap_active(const app_connectivity_t *s)
{
    return s && s->snapshot.wifi.ap_active;
}
const char *app_connectivity_ap_password(const app_connectivity_t *s)
{
    return app_connectivity_ap_active(s) ? (const char *)s->ap_config.ap.password : NULL;
}
esp_err_t app_connectivity_bt_enabled(app_connectivity_t *s,bool enabled)
{ return ready(s) ? app_shutter_system_control(enabled ? APP_SHUTTER_ENABLE : APP_SHUTTER_DISABLE,NULL) : ESP_ERR_INVALID_STATE; }
esp_err_t app_connectivity_bt_disconnect(app_connectivity_t *s)
{ return ready(s) ? app_shutter_system_control(APP_SHUTTER_DISCONNECT,NULL) : ESP_ERR_INVALID_STATE; }
esp_err_t app_connectivity_bt_forget(app_connectivity_t *s,const char *address)
{ return ready(s) ? app_shutter_system_control(APP_SHUTTER_FORGET,address) : ESP_ERR_INVALID_STATE; }
const mosaico_system_v1 *app_connectivity_services(app_connectivity_t *s) {return ready(s) ? &s->services : NULL;}
