#include "platform_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PHONE_PORT=8081, PHONE_CONTROL_PORT=32769 };

typedef struct {
    void *owner;
    bool (*submit)(void *,app_phone_action_t,uint32_t *);
    app_phone_result_t (*result)(void *,uint32_t);
    platform_photo_share_t *photos;
    platform_radio_t *radio;
} phone_service_t;

static bool phone_client(httpd_req_t *request)
{
    char value[4];
    return httpd_req_get_hdr_value_str(request,"X-Mosaico-Remote",value,sizeof(value))==ESP_OK
        && !strcmp(value,"1");
}

static esp_err_t action(httpd_req_t *request)
{
    static const char *const names[]={
        [PHONE_MIRROR]="mirror", [PHONE_PHOTO]="photo", [PHONE_RECORD]="record",
        [PHONE_RECORD_STOP]="record-stop", [PHONE_RADIO]="radio",
        [PHONE_RADIO_STOP]="radio-stop", [PHONE_MIRROR_STOP]="mirror-stop",
    };
    char name[16];
    if(!phone_client(request) || !request->content_len || request->content_len>=sizeof(name))
        return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Invalid action");
    size_t size=request->content_len;
    for(size_t received=0;received<size;) {
        int n=httpd_req_recv(request,name+received,size-received);
        if(n<=0)return ESP_FAIL;
        received+=(size_t)n;
    }
    for(unsigned i=1;i<sizeof(names)/sizeof(names[0]);++i) {
        if(strlen(names[i])!=size || memcmp(name,names[i],size))continue;
        phone_service_t *s=request->user_ctx;
        uint32_t id;
        if(!s->submit(s->owner,(app_phone_action_t)i,&id)) {
            httpd_resp_set_status(request,"409 Conflict");
            return httpd_resp_sendstr(request,"busy");
        }
        char response[48];snprintf(response,sizeof(response),"{\"id\":%lu}",(unsigned long)id);
        httpd_resp_set_type(request,"application/json");
        httpd_resp_set_hdr(request,"Cache-Control","no-store");
        return httpd_resp_sendstr(request,response);
    }
    return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Unknown action");
}

static esp_err_t action_result(httpd_req_t *request)
{
    char query[20],key[12];
    if(!phone_client(request) || httpd_req_get_url_query_str(request,query,sizeof(query))!=ESP_OK
        || httpd_query_key_value(query,"id",key,sizeof(key))!=ESP_OK
        || strspn(key,"0123456789")!=strlen(key))
        return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Invalid action ID");
    unsigned long id=strtoul(key,NULL,10);
    if(!id || id>UINT32_MAX || strlen(key)>10)
        return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Invalid action ID");
    phone_service_t *s=request->user_ctx;
    static const char *const names[]={"pending","done","busy","failed"};
    httpd_resp_set_hdr(request,"Cache-Control","no-store");
    return httpd_resp_sendstr(request,names[s->result(s->owner,(uint32_t)id)]);
}

esp_err_t app_platform_phone_start(app_platform_t *p,void *owner,
    bool (*submit)(void *,app_phone_action_t,uint32_t *),
    app_phone_result_t (*result)(void *,uint32_t))
{
    phone_service_t *s=calloc(1,sizeof(*s));
    if(!s)return ESP_ERR_NO_MEM;
    s->owner=owner;s->submit=submit;s->result=result;
    p->radio_catalog_lock=xSemaphoreCreateMutex();
    if(!p->radio_catalog_lock){free(s);return ESP_ERR_NO_MEM;}
    httpd_config_t config=HTTPD_DEFAULT_CONFIG();
    config.server_port=PHONE_PORT;config.ctrl_port=PHONE_CONTROL_PORT;
    config.stack_size=8192;config.max_uri_handlers=12;config.max_open_sockets=3;
    config.open_fn=platform_ap_http_open;config.lru_purge_enable=true;
    config.uri_match_fn=httpd_uri_match_wildcard;
    config.recv_wait_timeout=2;config.send_wait_timeout=2;
    httpd_handle_t server=NULL;
    esp_err_t error=httpd_start(&server,&config);
    const httpd_uri_t routes[]={
        {.uri="/control/action",.method=HTTP_POST,.handler=action,.user_ctx=s},
        {.uri="/control/result",.method=HTTP_GET,.handler=action_result,.user_ctx=s},
        {.uri="/recordings",.method=HTTP_GET,.handler=platform_phone_recording_list},
        {.uri="/recording/info",.method=HTTP_GET,.handler=platform_phone_recording_info},
        {.uri="/recording/audio",.method=HTTP_GET,.handler=platform_phone_recording_audio},
    };
    for(unsigned i=0;error==ESP_OK && i<sizeof(routes)/sizeof(routes[0]);++i)
        error=httpd_register_uri_handler(server,&routes[i]);
    if(error==ESP_OK)error=platform_phone_photo_start(server,&s->photos);
    if(error==ESP_OK)error=platform_phone_radio_start(server,p,&s->radio);
    /* This listener owns its routes until reboot and is separate from App teardown. */
    if(error==ESP_OK)return ESP_OK;
    if(server && httpd_stop(server)!=ESP_OK)return error;
    platform_phone_photo_free(s->photos);
    free(s->radio);
    vSemaphoreDelete(p->radio_catalog_lock);p->radio_catalog_lock=NULL;
    free(s);
    return error;
}
