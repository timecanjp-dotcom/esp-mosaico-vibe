#include "platform_internal.h"
#include "radio_catalog.h"
#include "mosaico_app_v2.h"
#include "esp_timer.h"
#include "nvs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RADIO_PATH "/radio/stations"
#define RADIO_SERVICE_HEADER "X-Mosaico-Radio"
#define RADIO_NVS "online_radio"
#define RADIO_NVS_KEY "stations_v1"

struct platform_radio {
    app_platform_t *platform;
    char current[MOSAICO_RADIO_WIRE_BYTES],incoming[MOSAICO_RADIO_WIRE_BYTES];
    size_t length;
    bool desktop, ready;
};

static bool owns_radio(const app_platform_t *p)
{ return !strcmp(p->foreground_id,"online_radio"); }

static esp_err_t read_catalog(char *out,size_t *size)
{
    nvs_handle_t nvs;
    esp_err_t error=nvs_open(RADIO_NVS,NVS_READONLY,&nvs);
    if (error==ESP_OK) {
        *size=MOSAICO_RADIO_WIRE_BYTES;
        error=nvs_get_blob(nvs,RADIO_NVS_KEY,out,size);
        nvs_close(nvs);
    }
    if (error==ESP_ERR_NVS_NOT_FOUND) {
        *size=strlen(radio_catalog_defaults);
        memcpy(out,radio_catalog_defaults,*size);
        return ESP_OK;
    }
    if (error!=ESP_OK) return error;
    return radio_catalog_decode(out,*size,NULL) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

static esp_err_t write_catalog(const char *input,size_t size)
{
    nvs_handle_t nvs;
    esp_err_t error=nvs_open(RADIO_NVS,NVS_READWRITE,&nvs);
    if (error!=ESP_OK) return error;
    error=nvs_set_blob(nvs,RADIO_NVS_KEY,input,size);
    if (error==ESP_OK) error=nvs_commit(nvs);
    nvs_close(nvs);
    return error;
}

static int load_catalog(void *context,mosaico_radio_catalog *out)
{
    app_platform_t *p=context;
    if (!owns_radio(p) || !out) return MOSAICO_ERROR;
    char *buffer=malloc(MOSAICO_RADIO_WIRE_BYTES);
    if (!buffer) return MOSAICO_ERROR;
    size_t size=0;
    bool success=read_catalog(buffer,&size)==ESP_OK && radio_catalog_decode(buffer,size,out);
    free(buffer);
    return success ? MOSAICO_OK : MOSAICO_ERROR;
}

static esp_err_t reply(httpd_req_t *request,const char *status,const char *body,size_t size)
{
    if (httpd_resp_set_status(request,status)!=ESP_OK
        || httpd_resp_set_type(request,"text/plain; charset=utf-8")!=ESP_OK
        || httpd_resp_set_hdr(request,"Cache-Control","no-store")!=ESP_OK
        || httpd_resp_set_hdr(request,RADIO_SERVICE_HEADER,"1")!=ESP_OK) return ESP_FAIL;
    return httpd_resp_send(request,body,(ssize_t)size);
}

static void etag(const platform_radio_t *s,char out[11])
{ snprintf(out,11,"\"%08lx\"",(unsigned long)radio_catalog_revision(s->current,s->length)); }

static esp_err_t stations_impl(httpd_req_t *request)
{
    platform_radio_t *s=request->user_ctx;
    if(read_catalog(s->current,&s->length)!=ESP_OK)
        return reply(request,"500 Internal Server Error","catalog",7);
    char revision[11];etag(s,revision);
    if (request->method==HTTP_GET) {
        if (httpd_resp_set_hdr(request,"ETag",revision)!=ESP_OK) return ESP_FAIL;
        return reply(request,"200 OK",s->current,s->length);
    }
    char version[4],match[11];
    if (httpd_req_get_hdr_value_str(request,RADIO_SERVICE_HEADER,version,sizeof(version))!=ESP_OK
        || strcmp(version,"1")) return reply(request,"400 Bad Request","protocol",8);
    if (httpd_req_get_hdr_value_str(request,"If-Match",match,sizeof(match))!=ESP_OK
        || strcmp(match,revision)) return reply(request,"412 Precondition Failed","stale",5);
    size_t size=request->content_len;
    if (size<sizeof(MOSAICO_RADIO_WIRE_HEADER)-1 || size>sizeof(s->incoming))
        return reply(request,"400 Bad Request","length",6);
    const int64_t deadline=esp_timer_get_time()+3000000;
    for (size_t got=0;got<size;) {
        if (esp_timer_get_time()>=deadline) return ESP_FAIL;
        int read=httpd_req_recv(request,s->incoming+got,size-got);
        if (read<=0) return ESP_FAIL;
        got+=(size_t)read;
    }
    if (!radio_catalog_decode(s->incoming,size,NULL)) return reply(request,"400 Bad Request","station",7);
    if (size!=s->length || memcmp(s->current,s->incoming,size)) {
        if (write_catalog(s->incoming,size)!=ESP_OK) return reply(request,"500 Internal Server Error","save",4);
        memcpy(s->current,s->incoming,size);s->length=size;
    }
    etag(s,revision);
    if (httpd_resp_set_hdr(request,"ETag",revision)!=ESP_OK) return ESP_FAIL;
    return reply(request,"200 OK",s->current,s->length);
}

static esp_err_t stations(httpd_req_t *request)
{
    platform_radio_t *s=request->user_ctx;
    SemaphoreHandle_t lock=s->platform->radio_catalog_lock;
    if(lock && xSemaphoreTake(lock,pdMS_TO_TICKS(4500))!=pdTRUE)
        return reply(request,"503 Service Unavailable","busy",4);
    esp_err_t result=stations_impl(request);
    if(lock)xSemaphoreGive(lock);
    return result;
}

static esp_err_t register_catalog(httpd_handle_t server,platform_radio_t *s)
{
    const httpd_uri_t get={.uri=RADIO_PATH,.method=HTTP_GET,.handler=stations,.user_ctx=s};
    const httpd_uri_t put={.uri=RADIO_PATH,.method=HTTP_PUT,.handler=stations,.user_ctx=s};
    esp_err_t error=httpd_register_uri_handler(server,&get);
    return error==ESP_OK ? httpd_register_uri_handler(server,&put) : error;
}

esp_err_t platform_phone_radio_start(httpd_handle_t server,app_platform_t *p,platform_radio_t **out)
{
    platform_radio_t *s=calloc(1,sizeof(*s));
    if(!s)return ESP_ERR_NO_MEM;
    s->platform=p;
    *out=s;
    return register_catalog(server,s);
}

static int open_manager_for(app_platform_t *p,char *password,bool desktop)
{
    const char *credential=app_connectivity_ap_password(p->connectivity);
    if (!password || !credential || p->closing) return MOSAICO_ERROR;
    if (p->radio && p->radio->ready && p->radio->desktop==desktop) {
        strcpy(password,credential);
        return MOSAICO_OK;
    }
    if (p->radio || p->server || p->wifi_started)
        return MOSAICO_ERROR;
    platform_radio_t *s=calloc(1,sizeof(*s));
    if (!s) return MOSAICO_ERROR;
    p->radio=s;s->desktop=desktop;s->platform=p;
    if (read_catalog(s->current,&s->length)!=ESP_OK) return MOSAICO_ERROR;
    strcpy(password,credential);
    if (platform_open_ap(p,MOSAICO_HOTSPOT_SSID,password,MOSAICO_HOTSPOT_CHANNEL)!=MOSAICO_OK) return MOSAICO_ERROR;
    p->http_config=(httpd_config_t)HTTPD_DEFAULT_CONFIG();
    p->http_config.server_port=8080;p->http_config.stack_size=8192;
    p->http_config.open_fn=platform_ap_http_open;
    p->http_config.recv_wait_timeout=2;p->http_config.send_wait_timeout=2;
    p->http_config.max_open_sockets=3;p->http_config.lru_purge_enable=true;
    if (httpd_start(&p->server,&p->http_config)!=ESP_OK) return MOSAICO_ERROR;
    if (register_catalog(p->server,s)!=ESP_OK) return MOSAICO_ERROR;
    s->ready=true;
    return MOSAICO_OK;
}

static int open_manager(void *context,char password[MOSAICO_RADIO_PASSWORD_BYTES])
{
    app_platform_t *p=context;
    return owns_radio(p) ? open_manager_for(p,password,false) : MOSAICO_ERROR;
}

int app_platform_home_hotspot_open(app_platform_t *p,char *password,size_t capacity)
{
    if (!p || capacity<MOSAICO_RADIO_PASSWORD_BYTES || p->scene) return MOSAICO_ERROR;
    return open_manager_for(p,password,true);
}

int app_platform_home_hotspot_close(app_platform_t *p)
{
    if (!p || !p->radio) return MOSAICO_OK;
    return p->radio->desktop ? platform_radio_close(p) : MOSAICO_ERROR;
}

int platform_radio_close(void *context)
{
    app_platform_t *p=context;
    if (!p->radio) return MOSAICO_OK;
    int result=platform_network_close(p);
    if (result!=MOSAICO_OK) return result;
    free(p->radio);p->radio=NULL;
    return MOSAICO_OK;
}

void platform_radio_services(app_platform_t *p)
{
    p->radio_service=(mosaico_radio_v1){.abi=MOSAICO_RADIO_ABI,.size=sizeof(p->radio_service),
        .context=p,.load=load_catalog,.open=open_manager,.close=platform_radio_close};
}
