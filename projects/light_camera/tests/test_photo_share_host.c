#include "photo_share_host_test_types.h"
#include "mosaico_hotspot.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct fake_queue { photo_share_wifi_t wifi;bool present; };
static struct {
    int mode_error,http_error,route_error,connect_error,network_busy,image_busy,view_error,ap_error;
    int mode,closed,shown,hidden,joins,route_count;
    int64_t now;bool connected;
    esp_netif_t ap,station;
    mosaico_photo_share_view view;
    char response[100],status[32];
    httpd_uri_t routes[2];
    wifi_config_t config;
    void (*released)(void *);void *release_context;
} f;
void esp_fill_random(void *p,size_t size){static unsigned n;memset(p,++n,size);}
int64_t esp_timer_get_time(void){return f.now;}
int esp_netif_get_ip_info(esp_netif_t *netif,esp_netif_ip_info_t *ip)
{ip->ip.addr=netif==&f.station ? (f.connected ? 0x2a01a8c0u : 0) : 0x0104a8c0u;return 0;}
esp_netif_t *esp_netif_create_default_wifi_sta(void){return &f.station;}
void esp_netif_destroy_default_wifi(esp_netif_t *p){assert(p==&f.station);}
int esp_wifi_set_mode(int mode){f.mode=mode;return f.mode_error;}
int esp_wifi_disconnect(void){f.connected=false;return 0;}
int esp_wifi_set_config(int iface,const wifi_config_t *config){assert(iface==WIFI_IF_STA);f.config=*config;return 0;}
int esp_wifi_connect(void){++f.joins;return f.connect_error;}
int esp_wifi_sta_get_ap_info(wifi_ap_record_t *record){(void)record;return f.connected ? 0 : -1;}
QueueHandle_t xQueueCreate(unsigned count,size_t size){assert(count==1 && size==sizeof(photo_share_wifi_t));return calloc(1,sizeof(struct fake_queue));}
int xQueueSend(QueueHandle_t q,const void *p,unsigned wait){(void)wait;if(q->present)return 0;q->wifi=*(const photo_share_wifi_t *)p;q->present=true;return 1;}
int xQueueReceive(QueueHandle_t q,void *p,unsigned wait){(void)wait;if(!q->present)return 0;*(photo_share_wifi_t *)p=q->wifi;q->present=false;return 1;}
void vQueueDelete(QueueHandle_t q){free(q);}
int httpd_resp_set_status(httpd_req_t *p,const char *v){(void)p;strcpy(f.status,v);return 0;}
int httpd_resp_set_type(httpd_req_t *p,const char *v){(void)p;(void)v;return 0;}
int httpd_resp_set_hdr(httpd_req_t *p,const char *k,const char *v){(void)p;(void)k;(void)v;return 0;}
int httpd_resp_send_chunk(httpd_req_t *p,const void *v,size_t n)
{(void)p;if(v && n<sizeof(f.response)){memcpy(f.response,v,n);f.response[n]=0;}return 0;}
int httpd_resp_send_err(httpd_req_t *p,int code,const char *v){(void)p;(void)code;(void)v;return 0;}
int httpd_req_get_hdr_value_str(httpd_req_t *p,const char *k,char *out,size_t n){(void)p;(void)k;(void)n;strcpy(out,"application/x-www-form-urlencoded");return 0;}
static const char body[]="ssid=Home&password=12345678";
int httpd_req_recv(httpd_req_t *p,char *out,size_t n){(void)p;assert(n==strlen(body));memcpy(out,body,n);return (int)n;}
int httpd_start(httpd_handle_t *server,const httpd_config_t *cfg){assert(cfg->server_port==8080);if(f.http_error)return -1;*server=&f;return 0;}
int httpd_register_uri_handler(httpd_handle_t server,const httpd_uri_t *r){(void)server;f.routes[f.route_count++]=*r;return f.route_error;}
bool httpd_uri_match_wildcard(const char *a,const char *b,size_t n){(void)a;(void)b;(void)n;return true;}
int platform_open_ap(void *context,const char *ssid,const char *password,unsigned channel)
{app_platform_t *p=context;assert(!strcmp(ssid,MOSAICO_HOTSPOT_SSID) && !strcmp(password,MOSAICO_HOTSPOT_PASSWORD) && channel==MOSAICO_HOTSPOT_CHANNEL);p->wifi_started=true;p->netif=&f.ap;return f.ap_error;}
int platform_network_close(app_platform_t *p){++f.closed;if(f.network_busy)return MOSAICO_BUSY;p->server=NULL;p->wifi_started=false;p->netif=NULL;return 0;}
int platform_image_close(app_platform_t *p)
{if(f.image_busy)return MOSAICO_BUSY;if(f.released){f.released(f.release_context);f.released=NULL;}for(unsigned i=0;i<2;++i){free(p->rgb[i].bytes);p->rgb[i].bytes=NULL;}p->canvas_visible=false;return 0;}
void *heap_caps_aligned_alloc(size_t align,size_t size,unsigned flags){(void)align;(void)flags;return malloc(size);}
int esp_gsp_canvas_try_push(void *ui,uint16_t bind,const void *pixels,size_t stride,void (*released)(void *),void *context)
{(void)ui;(void)bind;assert(pixels && stride==960);if(f.released)f.released(f.release_context);f.released=released;f.release_context=context;return 0;}

esp_netif_t *esp_netif_get_handle_from_ifkey(const char *key)
{ assert(!strcmp(key,"WIFI_AP_DEF"));return &f.ap; }
void app_connectivity_snapshot(void *context,mosaico_connection_snapshot_t *snapshot)
{
    assert(context);memset(snapshot,0,sizeof(*snapshot));
    snapshot->wifi.state=f.connected ? MOSAICO_WIFI_IP_READY : MOSAICO_WIFI_IDLE;
    if (f.connected) strcpy(snapshot->wifi.ip,"192.168.1.42");
}
int platform_photo_share_view(void *,mosaico_photo_share_view *);
static int poll_view(app_platform_t *p)
{int result=platform_photo_share_poll(p);if(result==0)assert(platform_photo_share_view(p,&f.view)==0);return result;}
int main(void)
{
    app_platform_t *p=calloc(1,sizeof(*p));assert(p);p->connectivity=&f;strcpy(p->foreground_id,"light_camera");f.now=1;
    f.connected=true;
    assert(platform_photo_share_open(p)==0 && f.route_count==2 && p->photo_share && p->wifi_started);
    assert(poll_view(p)==0 && f.view.state==MOSAICO_SHARE_LAN);
    assert(strstr(f.view.url,"192.168.1.42:8080/s/"));char first_url[96];strcpy(first_url,f.view.url);
    assert(!strcmp(f.routes[1].uri,"/photos/session") && !strcmp(f.view.password,MOSAICO_HOTSPOT_PASSWORD));
    httpd_req_t request={.user_ctx=f.routes[1].user_ctx,.method=HTTP_GET,.uri=f.routes[1].uri};
    assert(f.routes[1].handler(&request)==0 && !strcmp(f.status,"200 OK") && strstr(f.response,"\"protocol\":1"));
    assert(strstr(f.response,strstr(f.view.url,"/s/")));
    assert(platform_photo_share_close(p)==0 && f.connected && !p->photo_share);
    f.ap_error=MOSAICO_ERROR;f.route_count=0;
    assert(platform_photo_share_open(p)==0 && poll_view(p)==0 && f.view.state==MOSAICO_SHARE_LAN);
    request.user_ctx=f.routes[1].user_ctx;
    assert(f.routes[1].handler(&request)==0 && !strcmp(f.status,"404 Not Found"));
    assert(platform_photo_share_close(p)==0 && f.connected);
    f.ap_error=0;
    f.route_count=0;assert(platform_photo_share_open(p)==0);
    assert(poll_view(p)==0 && strcmp(first_url,f.view.url));
    f.connected=false;f.now+=250000;
    assert(poll_view(p)==0 && f.view.state==MOSAICO_SHARE_HOTSPOT && p->wifi_started);
    assert(strstr(f.view.url,"192.168.4.1:8080/s/"));
    f.network_busy=1;assert(platform_photo_share_close(p)==MOSAICO_BUSY && p->photo_share);
    f.network_busy=0;f.image_busy=1;assert(platform_photo_share_close(p)==MOSAICO_BUSY && p->photo_share);
    f.image_busy=0;assert(platform_photo_share_close(p)==0 && !p->photo_share && !p->server);
    f.route_count=0;assert(platform_photo_share_open(p)==0 && p->wifi_started);
    assert(poll_view(p)==0 && f.view.state==MOSAICO_SHARE_HOTSPOT);
    assert(platform_photo_share_close(p)==0 && !p->wifi_started);
    f.http_error=-1;assert(platform_photo_share_open(p)==MOSAICO_ERROR);assert(platform_photo_share_close(p)==0);
    f.http_error=0;f.route_error=-1;f.route_count=0;
    assert(platform_photo_share_open(p)==MOSAICO_ERROR);assert(platform_photo_share_close(p)==0);
    p->foreground_id[0]=0;assert(platform_photo_share_open(p)==MOSAICO_ERROR && !p->photo_share);
    free(p);puts("photo host: system STA reuse/preservation, AP fallback/lease release, failure rollback, close fences and token rotation passed");
}
