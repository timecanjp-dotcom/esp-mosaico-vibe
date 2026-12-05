#include "app_transfer_rpc.h"
#include "esp_iris.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static esp_iris_rpc_handler_t handlers[2];
static void *contexts[2];
static unsigned writes;
esp_err_t esp_iris_rpc_register(uint16_t service,uint16_t method,esp_iris_rpc_handler_t handler,void *ctx)
{
    assert(service==0x4d41 && method>=1 && method<=2);
    handlers[method-1]=handler;contexts[method-1]=ctx;return 0;
}
esp_err_t esp_iris_rpc_unregister(uint16_t service,uint16_t method)
{
    (void)service;(void)method;return 0;
}
uint32_t esp_random(void) { return 0x12345678; }
/* This harness isolates the real mailbox wrapper; streaming/store code is
 * separately tested under ASan/UBSan, with actual filesystem and SHA-256. */
typedef struct app_transfer app_transfer_t;
app_transfer_t *app_transfer_create(const char *root) { (void)root;return (app_transfer_t *)&writes; }
void app_transfer_destroy(app_transfer_t *ctx) { (void)ctx; }
bool app_transfer_receiving(const app_transfer_t *ctx) { (void)ctx;return false; }
void app_transfer_execute(app_transfer_t *ctx,const uint8_t *p,size_t size,uint8_t response[12])
{
    (void)ctx;assert(size==1 && p[0]==4);++writes;memset(response,0,12);
}
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static int call(unsigned method,const uint8_t *p,size_t n,uint8_t response[24])
{
    esp_iris_rpc_request_t request={.method_id=method,.payload=p,.payload_size=n};
    size_t bytes=0;
    int result=handlers[method-1](&request,response,24,&bytes,contexts[method-1]);
    if (!result) assert(bytes==24);
    return result;
}
int main(void)
{
    app_transfer_rpc_t *rpc=NULL;
    assert(app_transfer_rpc_start("/not-used",&rpc)==0);
    uint8_t response[24],wire[]={0x78,0x56,0x34,0x12,1,0,0,0,4};
    assert(call(2,NULL,0,response)==0 && get32(response)==0x12345678);
    assert(get32(response+4)==0 && get32(response+8)==0);
    assert(call(1,wire,sizeof(wire),response)==0 && get32(response+8)==1);
    assert(app_transfer_rpc_busy(rpc));
    assert(call(1,wire,sizeof(wire),response)==0); /* lost ack: replay, no extra work */
    wire[8]=5;assert(call(1,wire,sizeof(wire),response)!=0);wire[8]=4;
    wire[4]=2;assert(call(1,wire,sizeof(wire),response)!=0);wire[4]=1;
    assert(app_transfer_rpc_poll(rpc,true));assert(writes==1);
    assert(!app_transfer_rpc_poll(rpc,true));assert(writes==1);
    assert(call(1,wire,sizeof(wire),response)==0 && get32(response+8)==2);
    assert(!app_transfer_rpc_busy(rpc));
    assert(call(2,wire,1,response)!=0);
    wire[0]^=1;assert(call(1,wire,sizeof(wire),response)!=0);wire[0]^=1;
    wire[4]=3;assert(call(1,wire,sizeof(wire),response)!=0);
    wire[4]=2;assert(call(1,wire,sizeof(wire),response)==0);
    assert(!app_transfer_rpc_poll(rpc,false)); /* foreground App excludes all I/O */
    assert(writes==1);
    assert(call(2,NULL,0,response)==0 && (int32_t)get32(response+12)==-4);
    wire[4]=3;assert(call(1,wire,sizeof(wire),response)==0);
    assert(app_transfer_rpc_poll(rpc,true));assert(writes==2);
    puts("RPC mailbox: replay/sequence/cookie/foreground exclusion passed");
    /* Component lives until reboot; no live unregister/teardown is exposed. */
    return 0;
}
