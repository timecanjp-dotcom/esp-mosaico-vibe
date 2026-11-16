#ifdef MOSAICO_SHARE_HOST_TEST
#include "photo_share_host_test_types.h"
#else
#include "platform_internal.h"
#include "mosaico_app_v2.h"
#include "app_shell.h"
#include "app_storage.h"
#include "photo_share.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { SHARE_PORT=8080 };
struct platform_photo_share {
    app_platform_t *platform;
    photo_share_t *files;
    mosaico_photo_share_view view,last_view;
    mosaico_connection_snapshot_t connection;
    esp_netif_ip_info_t ip;
    uint8_t random[24];
    char token[33],directory[160],route[48],painted_url[96],hotspot[33],password[17];
    int64_t next_poll,request_deadline;
    atomic_bool stopping;
    bool view_valid,painted;
};
static int headers(void *context,unsigned status,const char *type,const char *disposition)
{
    httpd_req_t *request=context;
    const char *text=status==200 ? "200 OK" : status==400 ? "400 Bad Request"
        : status==404 ? "404 Not Found" : status==405 ? "405 Method Not Allowed" : "500 Internal Server Error";
    if (httpd_resp_set_status(request,text)!=ESP_OK || httpd_resp_set_type(request,type)!=ESP_OK
        || httpd_resp_set_hdr(request,"Cache-Control","no-store")!=ESP_OK
        || httpd_resp_set_hdr(request,"Referrer-Policy","no-referrer")!=ESP_OK
        || httpd_resp_set_hdr(request,"X-Content-Type-Options","nosniff")!=ESP_OK
        || httpd_resp_set_hdr(request,"Content-Security-Policy","default-src 'none'; img-src 'self'; style-src 'unsafe-inline'; form-action 'self'; base-uri 'self'; frame-ancestors 'none'")!=ESP_OK) return -1;
    return disposition && httpd_resp_set_hdr(request,"Content-Disposition",disposition)!=ESP_OK ? -1 : 0;
}
static int send_bytes(void *context,const void *bytes,size_t size)
{
    httpd_req_t *request=context;platform_photo_share_t *s=request->user_ctx;
    if (atomic_load(&s->stopping) || esp_timer_get_time()>s->request_deadline) return -1;
    return httpd_resp_send_chunk(request,bytes,size)==ESP_OK ? 0 : -1;
}
static esp_err_t request_handler(httpd_req_t *request)
{
    platform_photo_share_t *s=request->user_ctx;
    if (atomic_load(&s->stopping)) return ESP_FAIL;
    s->request_deadline=esp_timer_get_time()+3000000;
    const photo_share_response_t response={.context=request,.headers=headers,.send=send_bytes};
    return photo_share_handle(s->files,"GET",request->uri,NULL,0,&response)==0 ? ESP_OK : ESP_FAIL;
}
static void hex_bytes(char *out,const uint8_t *in,unsigned n)
{
    static const char hex[]="demo-passwordcdef";
    for (unsigned i=0;i<n;++i) { out[i*2]=hex[in[i]>>4];out[i*2+1]=hex[in[i]&15]; }
    out[n*2]=0;
}
static int update_address(platform_photo_share_t *s,const char *address)
{
    int n=snprintf(s->view.address,sizeof(s->view.address),"%s:%u",address,SHARE_PORT);
    if (n<0 || (size_t)n>=sizeof(s->view.address)) return MOSAICO_ERROR;
    n=snprintf(s->view.url,sizeof(s->view.url),"http://%s/s/%s/",s->view.address,s->token);
    return n>0 && (size_t)n<sizeof(s->view.url) ? MOSAICO_OK : MOSAICO_ERROR;
}
static int hotspot(platform_photo_share_t *s)
{
    app_platform_t *p=s->platform;
    if (!p->wifi_started && platform_open_ap(p,s->hotspot,s->password,6)!=MOSAICO_OK) return MOSAICO_ERROR;
    p->netif=esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (!p->netif || esp_netif_get_ip_info(p->netif,&s->ip)!=ESP_OK || !s->ip.ip.addr) return MOSAICO_ERROR;
    char address[16];snprintf(address,sizeof(address),IPSTR,IP2STR(&s->ip.ip));
    s->view.state=MOSAICO_SHARE_HOTSPOT;
    strcpy(s->view.ssid,s->hotspot);strcpy(s->view.password,s->password);
    return update_address(s,address);
}
int platform_photo_share_open(void *context)
{
    app_platform_t *p=context;
    if (p->closing || p->photo_share || p->server || p->wifi_started || !p->connectivity
        || strcmp(p->foreground_id,"light_camera")) return MOSAICO_ERROR;
    platform_photo_share_t *s=calloc(1,sizeof(*s));if (!s) return MOSAICO_ERROR;
    p->photo_share=s;s->platform=p;atomic_init(&s->stopping,false);
    esp_fill_random(s->random,sizeof(s->random));hex_bytes(s->token,s->random,16);
    snprintf(s->hotspot,sizeof(s->hotspot),"Mosaico-Photo-%02x%02x",s->random[16],s->random[17]);
    hex_bytes(s->password,s->random+18,6);
    app_connectivity_snapshot(p->connectivity,&s->connection);
    if (s->connection.wifi.state==MOSAICO_WIFI_IP_READY && s->connection.wifi.ip[0]) {
        s->view.state=MOSAICO_SHARE_LAN;strcpy(s->view.ssid,"系统 Wi-Fi");strcpy(s->view.password,"同一 Wi-Fi");
        if (update_address(s,s->connection.wifi.ip)!=MOSAICO_OK) return MOSAICO_ERROR;
    } else if (hotspot(s)!=MOSAICO_OK) return MOSAICO_ERROR;
    /* Radio entropy is active on either the existing station or leased AP. */
    esp_fill_random(s->random,16);hex_bytes(s->token,s->random,16);
    snprintf(s->view.url,sizeof(s->view.url),"http://%s/s/%s/",s->view.address,s->token);
    snprintf(s->directory,sizeof(s->directory),"%s/%s/data",APP_STORAGE_ROOT,p->foreground_id);
    s->files=photo_share_create(s->directory,s->token);if (!s->files) return MOSAICO_ERROR;
    p->http_config=(httpd_config_t)HTTPD_DEFAULT_CONFIG();
    p->http_config.server_port=SHARE_PORT;p->http_config.stack_size=8192;
    p->http_config.recv_wait_timeout=2;p->http_config.send_wait_timeout=2;
    p->http_config.max_open_sockets=3;p->http_config.lru_purge_enable=true;
    p->http_config.uri_match_fn=httpd_uri_match_wildcard;
    if (httpd_start(&p->server,&p->http_config)!=ESP_OK) return MOSAICO_ERROR;
    snprintf(s->route,sizeof(s->route),"/s/%s/*",s->token);
    httpd_uri_t route={.uri=s->route,.method=HTTP_GET,.handler=request_handler,.user_ctx=s};
    return httpd_register_uri_handler(p->server,&route)==ESP_OK ? MOSAICO_OK : MOSAICO_ERROR;
}
static void rgb_released(void *context)
{ platform_rgb_t *rgb=context;atomic_store(&rgb->borrowed,false); }
static int paint(platform_photo_share_t *s)
{
    app_platform_t *p=s->platform;
    if (strcmp(s->painted_url,s->view.url)) s->painted=false;
    if (!s->painted) {
        platform_rgb_t *rgb=NULL;
        for(unsigned i=0;i<2;++i) if(!atomic_load(&p->rgb[i].borrowed)) { rgb=&p->rgb[i];break; }
        if (!rgb) return MOSAICO_BUSY;
        if (!rgb->bytes) {
            rgb->bytes=heap_caps_aligned_alloc(64,PLATFORM_RGB_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
            if (!rgb->bytes) return MOSAICO_ERROR;
            rgb->capacity=PLATFORM_RGB_BYTES;
        }
        if (!photo_share_qr((uint16_t *)rgb->bytes,s->view.url)) return MOSAICO_ERROR;
        atomic_store(&rgb->borrowed,true);
        esp_gsp_err_t result=esp_gsp_canvas_try_push(p->ui,p->canvas_bind,rgb->bytes,960,rgb_released,rgb);
        if (result!=ESP_GSP_OK) { atomic_store(&rgb->borrowed,false);return result==ESP_GSP_ERR_TIMEOUT ? MOSAICO_BUSY : MOSAICO_ERROR; }
        p->canvas_active=true;p->canvas_visible=true;
        strcpy(s->painted_url,s->view.url);s->painted=true;
    }
    if (!s->view_valid || memcmp(&s->view,&s->last_view,sizeof(s->view))) {
        if (app_shell_photo_share_view(p->ui,&s->view)!=ESP_GSP_OK) return MOSAICO_ERROR;
        s->last_view=s->view;s->view_valid=true;
    }
    return MOSAICO_OK;
}
int platform_photo_share_poll(void *context)
{
    app_platform_t *p=context;platform_photo_share_t *s=p->photo_share;
    if (!s || !p->server || p->closing) return MOSAICO_ERROR;
    int64_t now=esp_timer_get_time();
    if (now>=s->next_poll) {
        s->next_poll=now+250000;
        app_connectivity_snapshot(p->connectivity,&s->connection);
        if (!p->wifi_started) {
            if (s->connection.wifi.state==MOSAICO_WIFI_IP_READY && s->connection.wifi.ip[0]) {
                if (update_address(s,s->connection.wifi.ip)!=MOSAICO_OK) return MOSAICO_ERROR;
            } else if (hotspot(s)!=MOSAICO_OK) return MOSAICO_ERROR;
        }
    }
    return paint(s);
}
int platform_photo_share_close(void *context)
{
    app_platform_t *p=context;platform_photo_share_t *s=p->photo_share;
    if (!s) return MOSAICO_OK;
    atomic_store(&s->stopping,true);
    /* Close our HTTP/AP lease only; system STA/profile survive App exit. */
    if (platform_network_close(p)!=MOSAICO_OK) return MOSAICO_BUSY;
    if (platform_image_close(p)!=MOSAICO_OK || app_shell_photo_share_hide(p->ui)!=ESP_GSP_OK) return MOSAICO_BUSY;
    photo_share_destroy(s->files);memset(s,0,sizeof(*s));free(s);p->photo_share=NULL;
    return MOSAICO_OK;
}
