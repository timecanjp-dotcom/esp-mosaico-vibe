#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <pthread.h>
#include <unistd.h>
typedef struct fake_http *esp_http_client_handle_t;
typedef struct {const char *url;int timeout_ms,buffer_size,buffer_size_tx;int (*crt_bundle_attach)(void *);} esp_http_client_config_t;
typedef struct fake_semaphore *SemaphoreHandle_t;
enum { ESP_OK=0,ESP_FAIL=-1,ESP_ERR_NO_MEM=0x101,ESP_ERR_INVALID_SIZE=0x104,ESP_ERR_NOT_SUPPORTED=0x106,
       ESP_ERR_HTTP_EAGAIN=0x7007,MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2 };
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define pdPASS 1
#define pdTRUE 1
#define portMAX_DELAY 0xffffffffu
#define pdMS_TO_TICKS(x) (x)
#define setsockopt fake_setsockopt
static int fake_setsockopt(int,int,int,const void *,socklen_t);
static void *heap_caps_calloc(size_t,size_t,int);
static int64_t esp_timer_get_time(void);
static void vTaskDelay(unsigned);
static SemaphoreHandle_t xSemaphoreCreateBinary(void);
static int xSemaphoreGive(SemaphoreHandle_t);
static int xSemaphoreTake(SemaphoreHandle_t,unsigned);
static void vSemaphoreDelete(SemaphoreHandle_t);
static int xTaskCreateWithCaps(void (*)(void *),const char *,unsigned,void *,unsigned,void *,unsigned);
static void vTaskDeleteWithCaps(void *);
static int esp_crt_bundle_attach(void *);
static esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *);
static int esp_http_client_cleanup(esp_http_client_handle_t);
static int esp_http_client_set_timeout_ms(esp_http_client_handle_t,int);
static int esp_http_client_get_socket(esp_http_client_handle_t);
static int esp_http_client_read(esp_http_client_handle_t,char *,int);
static int esp_http_client_set_url(esp_http_client_handle_t,const char *);
static int esp_http_client_set_header(esp_http_client_handle_t,const char *,const char *);
static int esp_http_client_get_url(esp_http_client_handle_t,char *,int);
static int esp_http_client_open(esp_http_client_handle_t,int);
static int esp_http_client_close(esp_http_client_handle_t);
static int64_t esp_http_client_fetch_headers(esp_http_client_handle_t);
static bool esp_http_client_is_chunked_response(esp_http_client_handle_t);
static bool esp_http_client_is_complete_data_received(esp_http_client_handle_t);
static int esp_http_client_get_status_code(esp_http_client_handle_t);
static int esp_http_client_set_redirection(esp_http_client_handle_t);
