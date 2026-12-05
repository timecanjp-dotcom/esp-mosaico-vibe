#ifdef MOSAICO_SHARE_HOST_TEST
#include "photo_share_host_test_types.h"
#else
#include "platform_internal.h"
#include "mosaico_app_v2.h"
#include "app_storage.h"
#include "photo_share.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "platform_photo_thumbnail.h"
#endif
#include "mosaico_hotspot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { SHARE_PORT=8080 };
struct platform_photo_share {
    app_platform_t *platform;
    photo_share_t *files;
#ifndef MOSAICO_SHARE_HOST_TEST
    platform_photo_thumbnail_t *thumbnail;
#endif
    mosaico_photo_share_view view;
    mosaico_connection_snapshot_t connection;
    esp_netif_ip_info_t ip;
    char token[33],directory[160],route[48],painted_url[96];
    int64_t next_poll,request_deadline;
    atomic_bool stopping,ap_ready;
    bool painted;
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
#ifndef MOSAICO_SHARE_HOST_TEST
static int thumbnail(void *context,int fd,size_t length)
{
    httpd_req_t *request=context;platform_photo_share_t *s=request->user_ctx;
    if (!s->thumbnail) s->thumbnail=platform_photo_thumbnail_create();
    const uint8_t *jpeg=NULL;
    size_t size=platform_photo_thumbnail_make(s->thumbnail,fd,length,&jpeg);
    if (!size) return headers(request,404,"text/plain",NULL) || send_bytes(request,NULL,0) ? -1 : 0;
    if (headers(request,200,"image/jpeg",NULL) || send_bytes(request,jpeg,size)) return -1;
    return send_bytes(request,NULL,0);
}
#endif
static esp_err_t request_handler(httpd_req_t *request)
{
    platform_photo_share_t *s=request->user_ctx;
    if (atomic_load(&s->stopping)) return ESP_FAIL;
    s->request_deadline=esp_timer_get_time()+3000000;
    const photo_share_response_t response={.context=request,.headers=headers,.send=send_bytes,
#ifndef MOSAICO_SHARE_HOST_TEST
        .thumbnail=thumbnail,
#endif
    };
    return photo_share_handle(s->files,"GET",request->uri,NULL,0,&response)==0 ? ESP_OK : ESP_FAIL;
}
static esp_err_t session_handler(httpd_req_t *request)
{
    platform_photo_share_t *s=request->user_ctx;
    bool allowed=!atomic_load(&s->stopping) && atomic_load(&s->ap_ready);
#ifndef MOSAICO_SHARE_HOST_TEST
    allowed=allowed && platform_ap_http_open(request->handle,httpd_req_to_sockfd(request))==ESP_OK;
#endif
    s->request_deadline=esp_timer_get_time()+3000000;
    if (!allowed) return headers(request,404,"text/plain",NULL) || send_bytes(request,NULL,0) ? ESP_FAIL : ESP_OK;
    char json[88];
    int size=snprintf(json,sizeof(json),"{\"protocol\":1,\"path\":\"/s/%s/\"}",s->token);
    if (size<=0 || (size_t)size>=sizeof(json) || headers(request,200,"application/json",NULL)
        || send_bytes(request,json,(size_t)size) || send_bytes(request,NULL,0)) return ESP_FAIL;
    return ESP_OK;
}
static void hex_bytes(char *out,const uint8_t *in,unsigned n)
{
    static const char hex[]="0123456789abcdef";
    for (unsigned i=0;i<n;++i) { out[i*2]=hex[in[i]>>4];out[i*2+1]=hex[in[i]&15]; }
    out[n*2]=0;
}
#ifndef MOSAICO_SHARE_HOST_TEST
void platform_phone_photo_free(platform_photo_share_t *s)
{
    if(!s)return;
    platform_photo_thumbnail_destroy(s->thumbnail);
    photo_share_destroy(s->files);
    free(s);
}

esp_err_t platform_phone_photo_start(httpd_handle_t server,platform_photo_share_t **out)
{
    platform_photo_share_t *s=calloc(1,sizeof(*s));
    if(!s)return ESP_ERR_NO_MEM;
    *out=s;
    atomic_init(&s->stopping,false);
    atomic_init(&s->ap_ready,true);
    uint8_t random[16];esp_fill_random(random,sizeof(random));
    hex_bytes(s->token,random,sizeof(random));
    s->files=photo_share_create(APP_STORAGE_ROOT "/light_camera/data",s->token);
    if(!s->files)return ESP_ERR_NO_MEM;
    snprintf(s->route,sizeof(s->route),"/s/%s/*",s->token);
    const httpd_uri_t body={.uri=s->route,.method=HTTP_GET,.handler=request_handler,.user_ctx=s};
    const httpd_uri_t session={.uri="/photos/session",.method=HTTP_GET,.handler=session_handler,.user_ctx=s};
    esp_err_t error=httpd_register_uri_handler(server,&body);
    return error==ESP_OK ? httpd_register_uri_handler(server,&session) : error;
}
#endif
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
#ifdef MOSAICO_SHARE_HOST_TEST
    const char *password=MOSAICO_HOTSPOT_PASSWORD;
#else
    const char *password=app_connectivity_ap_password(p->connectivity);
#endif
    if (!password) return MOSAICO_ERROR;
    if (!p->wifi_started && platform_open_ap(p,MOSAICO_HOTSPOT_SSID,password,
                                             MOSAICO_HOTSPOT_CHANNEL)!=MOSAICO_OK) return MOSAICO_ERROR;
    p->netif=esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (!p->netif || esp_netif_get_ip_info(p->netif,&s->ip)!=ESP_OK || !s->ip.ip.addr) return MOSAICO_ERROR;
    strcpy(s->view.ssid,MOSAICO_HOTSPOT_SSID);strcpy(s->view.password,password);
    atomic_store(&s->ap_ready,true);
    return MOSAICO_OK;
}
static int refresh_address(platform_photo_share_t *s)
{
    if (s->connection.wifi.state==MOSAICO_WIFI_IP_READY && s->connection.wifi.ip[0]) {
        s->view.state=MOSAICO_SHARE_LAN;
        return update_address(s,s->connection.wifi.ip);
    }
    if (!atomic_load(&s->ap_ready) && hotspot(s)!=MOSAICO_OK) return MOSAICO_ERROR;
    char address[16];snprintf(address,sizeof(address),IPSTR,IP2STR(&s->ip.ip));
    s->view.state=MOSAICO_SHARE_HOTSPOT;
    return update_address(s,address);
}
int platform_photo_share_open(void *context)
{
    app_platform_t *p=context;
    if (p->closing || p->photo_share || p->server || p->wifi_started || !p->connectivity
        || !p->foreground_id[0]) return MOSAICO_ERROR;
    platform_photo_share_t *s=calloc(1,sizeof(*s));if (!s) return MOSAICO_ERROR;
    p->photo_share=s;s->platform=p;atomic_init(&s->stopping,false);atomic_init(&s->ap_ready,false);
    app_connectivity_snapshot(p->connectivity,&s->connection);
    bool lan=s->connection.wifi.state==MOSAICO_WIFI_IP_READY && s->connection.wifi.ip[0];
    if (hotspot(s)!=MOSAICO_OK) {
        if (!lan || platform_network_close(p)!=MOSAICO_OK) return MOSAICO_ERROR;
        strcpy(s->view.ssid,"-");strcpy(s->view.password,"-");
    }
    /* Radio entropy is active on either the existing station or leased AP. */
    uint8_t random[16];esp_fill_random(random,sizeof(random));hex_bytes(s->token,random,sizeof(random));
    if (refresh_address(s)!=MOSAICO_OK) return MOSAICO_ERROR;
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
    const httpd_uri_t session={.uri="/photos/session",.method=HTTP_GET,.handler=session_handler,.user_ctx=s};
    if (httpd_register_uri_handler(p->server,&route)!=ESP_OK) return MOSAICO_ERROR;
    return httpd_register_uri_handler(p->server,&session)==ESP_OK ? MOSAICO_OK : MOSAICO_ERROR;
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
        if (refresh_address(s)!=MOSAICO_OK) return MOSAICO_ERROR;
    }
    return paint(s);
}
int platform_photo_share_close(void *context)
{
    app_platform_t *p=context;platform_photo_share_t *s=p->photo_share;
    if (!s) return MOSAICO_OK;
    atomic_store(&s->stopping,true);
    /* Close this HTTP session while the system continues to own Wi-Fi. */
    if (platform_network_close(p)!=MOSAICO_OK) return MOSAICO_BUSY;
    if (platform_image_close(p)!=MOSAICO_OK) return MOSAICO_BUSY;
#ifndef MOSAICO_SHARE_HOST_TEST
    platform_photo_thumbnail_destroy(s->thumbnail);
#endif
    photo_share_destroy(s->files);memset(s,0,sizeof(*s));free(s);p->photo_share=NULL;
    return MOSAICO_OK;
}

int platform_photo_share_view(void *context,mosaico_photo_share_view *out)
{
    app_platform_t *p=context;platform_photo_share_t *s=p->photo_share;
    if(!s || !out)return MOSAICO_ERROR;
    *out=s->view;return MOSAICO_OK;
}
