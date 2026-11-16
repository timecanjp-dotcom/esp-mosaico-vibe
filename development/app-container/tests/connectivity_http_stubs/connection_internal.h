#pragma once
#include "mosaico_system_v1.h"
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
typedef int esp_err_t;
enum { ESP_OK=0,ESP_FAIL=-1,ESP_ERR_NO_MEM=1,ESP_ERR_TIMEOUT=2,ESP_ERR_INVALID_SIZE=3,ESP_ERR_INVALID_STATE=4,
    HTTP_METHOD_GET,HTTP_METHOD_POST,MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2,pdTRUE=1,pdPASS=1,portMAX_DELAY=-1 };
typedef struct app_http_client app_http_client_t;
typedef struct app_connectivity {mosaico_connection_snapshot_t snapshot;app_http_client_t *http;} app_connectivity_t;
typedef void *SemaphoreHandle_t;
typedef void *TaskHandle_t;
typedef struct {const char *url;int timeout_ms;void (*crt_bundle_attach)(void);bool disable_auto_redirect;int buffer_size,buffer_size_tx;} esp_http_client_config_t;
typedef void *esp_http_client_handle_t;
SemaphoreHandle_t xSemaphoreCreateMutex(void);
int xSemaphoreTake(SemaphoreHandle_t,int);
void xSemaphoreGive(SemaphoreHandle_t);
void vSemaphoreDelete(SemaphoreHandle_t);
int xTaskCreate(void (*)(void *),const char *,int,void *,int,TaskHandle_t *);
void xTaskNotifyGive(TaskHandle_t);
void ulTaskNotifyTake(int,int);
void *heap_caps_malloc(size_t,unsigned);
int64_t esp_timer_get_time(void);
void esp_crt_bundle_attach(void);
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *);
int esp_http_client_set_method(void *,int);
int esp_http_client_set_header(void *,const char *,const char *);
int esp_http_client_open(void *,int);
int esp_http_client_write(void *,const char *,int);
int64_t esp_http_client_fetch_headers(void *);
int esp_http_client_read(void *,char *,int);
bool esp_http_client_is_complete_data_received(void *);
int esp_http_client_get_status_code(void *);
int esp_http_client_cleanup(void *);
int connection_http_start(void *,const char *,unsigned,const char *,const uint8_t *,size_t,uint32_t *);
int connection_http_read(void *,uint32_t,size_t,uint8_t *,size_t,size_t *,mosaico_http_result_t *);
int connection_http_finish(void *,uint32_t);
int app_connectivity_client_close(app_connectivity_t *);
