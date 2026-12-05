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
int platform_open_ap(void *context,const char *ssid,const char *password,unsigned channel)
{
    /* The legacy ELF ABI supplies credentials; the resident system owns the AP. */
    (void)ssid;(void)password;(void)channel;
    app_platform_t *p=context;
    if(p->closing || p->wifi_started || !p->connectivity)return MOSAICO_ERROR;
    if(!app_connectivity_ap_active(p->connectivity))
        return platform_error(p,"enable hotspot from the desktop Hotspot page",ESP_ERR_INVALID_STATE);
    atomic_store(&p->input,0);p->last_error=0;
    p->wifi_started=true;
    return MOSAICO_OK;
}
esp_err_t platform_ap_http_open(httpd_handle_t server,int socket)
{
    (void)server;int yes=1;
    /* IPv6-enabled IDF httpd accepts IPv4 clients on its dual-stack socket.
     * getsockname then returns ::ffff:192.168.4.1, not sockaddr_in. Keep
     * the AP-only restriction while admitting both representations. */
    struct sockaddr_storage local={0};socklen_t size=sizeof(local);
    if(getsockname(socket,(struct sockaddr*)&local,&size)!=0 || size>sizeof(local))return ESP_FAIL;
    uint32_t address=0;
    if(local.ss_family==AF_INET && size>=sizeof(struct sockaddr_in)) {
        address=((const struct sockaddr_in*)&local)->sin_addr.s_addr;
    }
#if CONFIG_LWIP_IPV6
    else if(local.ss_family==AF_INET6 && size>=sizeof(struct sockaddr_in6)) {
        static const uint8_t mapped[12]={0,0,0,0,0,0,0,0,0,0,0xff,0xff};
        const struct sockaddr_in6 *v6=(const struct sockaddr_in6*)&local;
        if(memcmp(v6->sin6_addr.s6_addr,mapped,sizeof(mapped))!=0)return ESP_FAIL;
        memcpy(&address,v6->sin6_addr.s6_addr+12,sizeof(address));
    }
#endif
    else return ESP_FAIL;
    if(address!=htonl(0xc0a80401u))return ESP_FAIL;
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
    if (p->closing || p->server || p->last_error || !p->wifi_started || !post || !mime || !info || !response_header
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
    p->http_config.open_fn=platform_ap_http_open;p->http_config.recv_wait_timeout=2;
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
    p->wifi_started=false;
    if (p->free_uploads) { vQueueDelete(p->free_uploads);p->free_uploads=NULL; }
    if (p->latest_upload) { vQueueDelete(p->latest_upload);p->latest_upload=NULL; }
    for (unsigned i=0;i<3;++i) { free(p->uploads[i]);p->uploads[i]=NULL; }
    return MOSAICO_OK;
}
