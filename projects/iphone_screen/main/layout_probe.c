#include "layout_probe.h"
#include "esp_iris.h"
#include "esp_flash.h"
#include "psa/crypto.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum { SERVICE=0x4d42, START=1, STATUS=2, OFFSET=0x610000, LENGTH=0x8f0000,
       CHUNK=2048, RESULT_BYTES=56 };
typedef struct { int32_t state; uint32_t done,total,erased; uint8_t sha[32]; int32_t error; } result_t;
static result_t result;
static atomic_flag lock=ATOMIC_FLAG_INIT;
static TaskHandle_t worker_task;
static void take(void){while(atomic_flag_test_and_set(&lock)) taskYIELD();}
static void give(void){atomic_flag_clear(&lock);}
static void worker(void *unused)
{
    (void)unused; uint8_t *buffer=malloc(CHUNK); psa_hash_operation_t hash=PSA_HASH_OPERATION_INIT;
    int status=buffer && psa_crypto_init()==PSA_SUCCESS && psa_hash_setup(&hash,PSA_ALG_SHA_256)==PSA_SUCCESS ? 0:-1;
    uint32_t erased=1,done=0;
    while(status==0 && done<LENGTH){size_t n=LENGTH-done<CHUNK?LENGTH-done:CHUNK;
        esp_err_t err=esp_flash_read(esp_flash_default_chip,buffer,OFFSET+done,n);
        if(err!=ESP_OK){status=-1;break;}
        for(size_t i=0;i<n;++i) erased &= buffer[i]==0xff;
        if(psa_hash_update(&hash,buffer,n)!=PSA_SUCCESS){status=-1;break;}
        done+=(uint32_t)n; take();result.done=done;give();vTaskDelay(1);
    }
    uint8_t digest[32];size_t digest_size=0;
    if(status==0 && (psa_hash_finish(&hash,digest,sizeof(digest),&digest_size)!=PSA_SUCCESS||digest_size!=32))status=-1;
    psa_hash_abort(&hash);free(buffer);take();result.done=done;result.erased=erased;
    result.error=status;result.state=status?3:2;if(!status)memcpy(result.sha,digest,32);worker_task=NULL;give();vTaskDelete(NULL);
}
static esp_err_t start_rpc(const esp_iris_rpc_request_t *r,uint8_t *out,size_t cap,size_t *size,void *ctx)
{
    (void)ctx;if(!r||r->payload_size||!out||cap<4||!size)return ESP_ERR_INVALID_ARG;
    take();if(result.state==1){give();return ESP_ERR_INVALID_STATE;}
    memset(&result,0,sizeof(result));result.state=1;result.total=LENGTH;give();
    if(xTaskCreate(worker,"layout_probe",4096,NULL,3,&worker_task)!=pdPASS){take();result.state=3;result.error=-1;give();return ESP_ERR_NO_MEM;}
    memset(out,0,4);memcpy(out,"LPB1",4);*size=4;return ESP_OK;
}
static esp_err_t status_rpc(const esp_iris_rpc_request_t *r,uint8_t *out,size_t cap,size_t *size,void *ctx)
{
    (void)ctx;if(!r||r->payload_size||!out||cap<RESULT_BYTES||!size)return ESP_ERR_INVALID_ARG;
    take();memcpy(out,"LPS1",4);memcpy(out+4,&result.state,4);memcpy(out+8,&result.done,4);
    memcpy(out+12,&result.total,4);memcpy(out+16,&result.erased,4);memcpy(out+20,&result.sha,32);
    memcpy(out+52,&result.error,4);give();*size=56;return ESP_OK;
}
esp_err_t layout_probe_start(void)
{
    esp_err_t e=esp_iris_rpc_register(SERVICE,START,start_rpc,NULL);if(e!=ESP_OK)return e;
    e=esp_iris_rpc_register(SERVICE,STATUS,status_rpc,NULL);
    if(e!=ESP_OK) {
        (void)esp_iris_rpc_unregister(SERVICE,START);
    }
    return e;
}
