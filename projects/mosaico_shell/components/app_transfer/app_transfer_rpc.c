#include "app_transfer_rpc.h"
#include "app_transfer.h"
#include "esp_iris.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include <stdlib.h>
#include <string.h>

enum { SERVICE=0x4d41, SUBMIT=1, STATUS=2, STATUS_BYTES=24 };
struct app_transfer_rpc {
    portMUX_TYPE lock;
    app_transfer_t *transfer;
    uint32_t cookie, sequence, phase;
    size_t size;
    uint8_t request[APP_TRANSFER_MAX_REQUEST];
    uint8_t result[APP_TRANSFER_RESPONSE];
};
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static void put32(uint8_t *p,uint32_t value)
{
    for (unsigned i=0;i<4;++i) p[i]=(uint8_t)(value>>(8*i));
}
static esp_err_t handler(const esp_iris_rpc_request_t *req,uint8_t *response,
                         size_t capacity,size_t *size,void *context)
{
    app_transfer_rpc_t *ctx=context;
    if (capacity<STATUS_BYTES || !size) return ESP_ERR_INVALID_SIZE;
    if ((req->method_id==STATUS && req->payload_size) ||
        (req->method_id==SUBMIT && (req->payload_size<9 ||
                                   req->payload_size>APP_TRANSFER_MAX_REQUEST+8)))
        return ESP_ERR_INVALID_ARG;
    esp_err_t result=ESP_OK;
    portENTER_CRITICAL(&ctx->lock);
    if (req->method_id==SUBMIT) {
        uint32_t cookie=get32(req->payload),sequence=get32(req->payload+4);
        size_t bytes=req->payload_size-8;
        if (cookie!=ctx->cookie || !sequence) result=ESP_ERR_INVALID_STATE;
        else if (sequence==ctx->sequence) {
            /* Same sequence can only replay the identical request. */
            if (bytes!=ctx->size || memcmp(ctx->request,req->payload+8,bytes))
                result=ESP_ERR_INVALID_STATE;
        } else if (ctx->phase==1 || ctx->sequence==UINT32_MAX || sequence!=ctx->sequence+1)
            result=ESP_ERR_INVALID_STATE;
        else {
            memcpy(ctx->request,req->payload+8,bytes);ctx->size=bytes;
            ctx->sequence=sequence;ctx->phase=1;
            memset(ctx->result,0,sizeof(ctx->result));
        }
    }
    if (result==ESP_OK) {
        put32(response,ctx->cookie);put32(response+4,ctx->sequence);
        put32(response+8,ctx->phase);memcpy(response+12,ctx->result,12);
        *size=STATUS_BYTES;
    }
    portEXIT_CRITICAL(&ctx->lock);
    return result;
}
esp_err_t app_transfer_rpc_start(const char *root,app_transfer_rpc_t **out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    *out=NULL;
    app_transfer_rpc_t *ctx=calloc(1,sizeof(*ctx));
    if (!ctx) return ESP_ERR_NO_MEM;
    ctx->lock=(portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    ctx->cookie=esp_random();if (!ctx->cookie) ctx->cookie=1;
    ctx->transfer=app_transfer_create(root);
    if (!ctx->transfer) { free(ctx);return ESP_ERR_NO_MEM; }
    esp_err_t err=esp_iris_rpc_register(SERVICE,SUBMIT,handler,ctx);
    if (err!=ESP_OK) goto fail;
    err=esp_iris_rpc_register(SERVICE,STATUS,handler,ctx);
    if (err==ESP_OK) { *out=ctx;return ESP_OK; }
    esp_iris_rpc_unregister(SERVICE,SUBMIT);
fail:
    app_transfer_destroy(ctx->transfer);free(ctx);return err;
}
bool app_transfer_rpc_poll(app_transfer_rpc_t *ctx,bool allow_write)
{
    portENTER_CRITICAL(&ctx->lock);
    bool pending=ctx->phase==1;
    portEXIT_CRITICAL(&ctx->lock);
    if (!pending) return false;
    uint8_t response[12]={0};
    if (allow_write) app_transfer_execute(ctx->transfer,ctx->request,ctx->size,response);
    else put32(response,(uint32_t)APP_TRANSFER_BUSY);
    /* Refresh even after failed removal: its durable marker may already have
     * hidden the app while interrupted reclamation awaits explicit retry. */
    bool activated=(ctx->request[0]==4 && get32(response)==0) || ctx->request[0]==7;
    portENTER_CRITICAL(&ctx->lock);
    memcpy(ctx->result,response,sizeof(response));ctx->phase=2;
    portEXIT_CRITICAL(&ctx->lock);
    return activated;
}
bool app_transfer_rpc_busy(app_transfer_rpc_t *ctx)
{
    portENTER_CRITICAL(&ctx->lock);
    bool pending=ctx->phase==1;
    portEXIT_CRITICAL(&ctx->lock);
    return pending || app_transfer_receiving(ctx->transfer);
}
