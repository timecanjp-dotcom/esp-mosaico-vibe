#include "platform_internal.h"
#include "mosaico_app_v2.h"
#include "esp_event.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "lwip/sockets.h"
#include "lwip/tcp.h"
#include <stdlib.h>
#include <string.h>
enum { AP_RX_STATIC=6, AP_RX_DYNAMIC=16, AP_TX_DYNAMIC=16, AP_RX_BA_WINDOW=6 };

int platform_open_ap(void *context,const char *ssid,const char *password,unsigned channel)
{
    app_platform_t *p=context;
    if (p->closing || p->wifi_initialized || !ssid || !password || !*ssid
            || strlen(ssid)>31 || strlen(password)<8 || strlen(password)>63
            || channel<1 || channel>11) return MOSAICO_ERROR;
    atomic_store(&p->input,0);
    p->last_error=0;
    if (!p->netif_stack_ready) {
        esp_err_t error=esp_netif_init();
        if (error!=ESP_OK) return platform_error(p,"netif init",error);
        p->netif_stack_ready=true;
    }
    esp_err_t result=esp_event_loop_create_default();
    if (result!=ESP_OK && result!=ESP_ERR_INVALID_STATE) return platform_error(p,"event loop",result);
    p->netif=esp_netif_create_default_wifi_ap();
    if (!p->netif) return platform_error(p,"AP netif",ESP_ERR_NO_MEM);
    p->wifi_init=(wifi_init_config_t)WIFI_INIT_CONFIG_DEFAULT();
    /* One screen-upload client: keep static RX >= negotiated block-ack
     * window, and bound dynamic pools so LCD/HTTP retain internal DMA RAM. */
    p->wifi_init.static_rx_buf_num=AP_RX_STATIC;
    p->wifi_init.dynamic_rx_buf_num=AP_RX_DYNAMIC;
    p->wifi_init.dynamic_tx_buf_num=AP_TX_DYNAMIC;
    p->wifi_init.rx_ba_win=AP_RX_BA_WINDOW;
    ESP_LOGI("platform","Before Wi-Fi init: internal free=%u largest=%u, PSRAM=%u",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    result=esp_wifi_init(&p->wifi_init);
    if (result!=ESP_OK) return platform_error(p,"wifi init",result);
    p->wifi_initialized=true;
    memset(&p->wifi_config,0,sizeof(p->wifi_config));
    memcpy(p->wifi_config.ap.ssid,ssid,strlen(ssid));
    memcpy(p->wifi_config.ap.password,password,strlen(password));
    p->wifi_config.ap.ssid_len=(uint8_t)strlen(ssid);
    p->wifi_config.ap.channel=(uint8_t)channel;
    p->wifi_config.ap.max_connection=1;
    p->wifi_config.ap.authmode=WIFI_AUTH_WPA2_PSK;
    p->wifi_config.ap.pmf_cfg.capable=true;
    result=esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (result!=ESP_OK) return platform_error(p,"wifi RAM storage",result);
    result=esp_wifi_set_mode(WIFI_MODE_AP);
    if (result!=ESP_OK) return platform_error(p,"wifi AP mode",result);
    result=esp_wifi_set_config(WIFI_IF_AP,&p->wifi_config);
    if (result!=ESP_OK) return platform_error(p,"wifi AP config",result);
    result=esp_wifi_start();
    if (result!=ESP_OK) return platform_error(p,"wifi start",result);
    p->wifi_started=true;
    result=esp_wifi_set_ps(WIFI_PS_NONE);
    return result==ESP_OK ? MOSAICO_OK : platform_error(p,"wifi power save",result);
}
static esp_err_t low_latency(httpd_handle_t server,int socket)
{
    (void)server;int yes=1;
    return setsockopt(socket,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof(yes))==0 ? ESP_OK : ESP_FAIL;
}
static void snapshot(app_platform_t *p)
{
    portENTER_CRITICAL(&p->info_lock);
    memcpy(p->info_snapshot,p->info,sizeof(p->info));
    memcpy(p->scale_snapshot,p->scale,sizeof(p->scale));
    portEXIT_CRITICAL(&p->info_lock);
}
static esp_err_t info_handler(httpd_req_t *request)
{
    app_platform_t *p=request->user_ctx;snapshot(p);
    httpd_resp_set_type(request,"application/json");
    httpd_resp_set_hdr(request,"Cache-Control","no-store");
    httpd_resp_set_hdr(request,p->response_header,p->scale_snapshot);
    return httpd_resp_sendstr(request,p->info_snapshot);
}
static esp_err_t upload_handler(httpd_req_t *request)
{
    app_platform_t *p=request->user_ctx;
    if (request->content_len<1 || request->content_len>p->max_bytes) {
        httpd_resp_send_err(request,HTTPD_413_CONTENT_TOO_LARGE,"payload length");
        return ESP_FAIL;
    }
    char mime[32];
    if (httpd_req_get_hdr_value_str(request,"Content-Type",mime,sizeof(mime))!=ESP_OK
            || strcmp(mime,p->mime)) {
        httpd_resp_set_status(request,"415 Unsupported Media Type");
        httpd_resp_sendstr(request,"content type");return ESP_FAIL;
    }
    uint8_t *bytes=NULL;
    if (xQueueReceive(p->free_uploads,&bytes,pdMS_TO_TICKS(100))!=pdTRUE) {
        httpd_resp_set_status(request,"503 Service Unavailable");
        httpd_resp_sendstr(request,"busy");return ESP_FAIL;
    }
    size_t received=0;
    int64_t deadline=esp_timer_get_time()+3000000;
    while (received<request->content_len) {
        if (esp_timer_get_time()>deadline) goto fail;
        int n=httpd_req_recv(request,(char *)bytes+received,request->content_len-received);
        if (n<=0) goto fail;
        received+=(size_t)n;
    }
    platform_upload_t old,upload={.bytes=bytes,.size=received};
    if (xQueueReceive(p->latest_upload,&old,0)==pdTRUE)
        if (xQueueSend(p->free_uploads,&old.bytes,0)!=pdTRUE) goto fail;
    if (xQueueSend(p->latest_upload,&upload,0)!=pdTRUE) goto fail;
    snapshot(p);
    httpd_resp_set_hdr(request,"Cache-Control","no-store");
    httpd_resp_set_hdr(request,p->response_header,p->scale_snapshot);
    return httpd_resp_sendstr(request,"queued");
fail:
    /* Queue invariants guarantee one slot for every checked-out buffer. A
     * failed give retains the allocation in uploads[] until network shutdown. */
    (void)xQueueSend(p->free_uploads,&bytes,0);
    return ESP_FAIL;
}
int platform_open_http(void *context,unsigned port,const char *post,const char *mime,
                       const char *info,const char *response_header,size_t max_bytes)
{
    app_platform_t *p=context;
    if (p->closing || p->server || !p->wifi_started || !post || !mime || !info || !response_header
            || post[0]!='/' || info[0]!='/' || strlen(post)>31 || strlen(info)>31
            || strlen(mime)>31 || !*response_header || strlen(response_header)>31
            || !port || port>65535 || !max_bytes
            || max_bytes>PLATFORM_MAX_BYTES) return MOSAICO_ERROR;
    strcpy(p->post_path,post);strcpy(p->info_path,info);strcpy(p->mime,mime);
    strcpy(p->response_header,response_header);
    p->max_bytes=max_bytes;p->leased_upload=NULL;
    p->free_uploads=xQueueCreate(3,sizeof(uint8_t *));
    p->latest_upload=xQueueCreate(1,sizeof(platform_upload_t));
    if (!p->free_uploads || !p->latest_upload) return platform_error(p,"HTTP queues",ESP_ERR_NO_MEM);
    for (unsigned i=0;i<3;++i) {
        p->uploads[i]=malloc(max_bytes);
        if (!p->uploads[i] || xQueueSend(p->free_uploads,&p->uploads[i],0)!=pdTRUE)
            return platform_error(p,"HTTP upload buffers",ESP_ERR_NO_MEM);
    }
    p->http_config=(httpd_config_t)HTTPD_DEFAULT_CONFIG();
    p->http_config.server_port=(uint16_t)port;p->http_config.stack_size=8192;
    p->http_config.open_fn=low_latency;p->http_config.recv_wait_timeout=2;
    p->http_config.send_wait_timeout=2;p->http_config.max_open_sockets=3;
    p->http_config.lru_purge_enable=true;
    esp_err_t result=httpd_start(&p->server,&p->http_config);
    if (result!=ESP_OK) return platform_error(p,"HTTP server",result);
    const httpd_uri_t get={.uri=p->info_path,.method=HTTP_GET,.handler=info_handler,.user_ctx=p};
    const httpd_uri_t put={.uri=p->post_path,.method=HTTP_POST,.handler=upload_handler,.user_ctx=p};
    result=httpd_register_uri_handler(p->server,&get);
    if (result==ESP_OK) result=httpd_register_uri_handler(p->server,&put);
    return result==ESP_OK ? MOSAICO_OK : platform_error(p,"HTTP routes",result);
}
int platform_set_info(void *context,const char *json,const char *scale)
{
    app_platform_t *p=context;
    if (!json || !scale || strlen(json)>=sizeof(p->info) || strlen(scale)>=sizeof(p->scale))
        return MOSAICO_ERROR;
    portENTER_CRITICAL(&p->info_lock);
    strcpy(p->info,json);strcpy(p->scale,scale);
    portEXIT_CRITICAL(&p->info_lock);
    return MOSAICO_OK;
}
int platform_take_upload(void *context,const uint8_t **bytes,size_t *size)
{
    app_platform_t *p=context;platform_upload_t upload;
    if (!bytes || !size || p->leased_upload || !p->latest_upload) return MOSAICO_ERROR;
    if (xQueueReceive(p->latest_upload,&upload,0)!=pdTRUE) return MOSAICO_BUSY;
    p->leased_upload=upload.bytes;*bytes=upload.bytes;*size=upload.size;
    return MOSAICO_OK;
}
int platform_release_upload(void *context,const uint8_t *bytes)
{
    app_platform_t *p=context;
    if (!bytes || bytes!=p->leased_upload) return MOSAICO_ERROR;
    if (xQueueSend(p->free_uploads,&bytes,0)!=pdTRUE) return MOSAICO_ERROR;
    p->leased_upload=NULL;return MOSAICO_OK;
}
int platform_network_close(app_platform_t *p)
{
    /* httpd_stop joins the server task before freeing any handler-owned bytes.
     * If stop fails, retain all resources and return retryable BUSY. */
    if (p->server) {
        if (httpd_stop(p->server)!=ESP_OK) return MOSAICO_BUSY;
        p->server=NULL;
    }
    if (p->leased_upload) return MOSAICO_BUSY;
    if (p->wifi_started) {
        if (esp_wifi_stop()!=ESP_OK) return MOSAICO_BUSY;
        p->wifi_started=false;
    }
    if (p->wifi_initialized) {
        if (esp_wifi_deinit()!=ESP_OK) return MOSAICO_BUSY;
        p->wifi_initialized=false;
    }
    if (p->netif) { esp_netif_destroy_default_wifi(p->netif);p->netif=NULL; }
    if (p->free_uploads) { vQueueDelete(p->free_uploads);p->free_uploads=NULL; }
    if (p->latest_upload) { vQueueDelete(p->latest_upload);p->latest_upload=NULL; }
    for (unsigned i=0;i<3;++i) { free(p->uploads[i]);p->uploads[i]=NULL; }
    return MOSAICO_OK;
}
