#include "app_receiver.h"
#include "app_shutter.h"
#include "frame_display.h"
#include <stdlib.h>
#include <stdio.h>
#include "lwip/sockets.h"
#include "lwip/tcp.h"
#include <stdatomic.h>
#include "bsp/button.h"
#include <string.h>
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define WIFI_SSID "Mosaico-Screen"
#define WIFI_PASSWORD "88888888"
#define WIFI_CHANNEL 6
#define HTTP_PORT 8080
#define RECEIVE_DEADLINE_US (3000000LL)
static const char *TAG = "screen_receiver";

typedef struct {
    frame_display_t *display;
    esp_netif_t *netif;
    httpd_handle_t server;
    wifi_config_t wifi;
    wifi_init_config_t init;
    httpd_config_t http;
    button_handle_t buttons[BSP_BUTTON_NUM];
    atomic_uint scale_mode;
    QueueHandle_t free_frames;
    QueueHandle_t latest_frame;
    TaskHandle_t render_task;
    uint8_t *frames[3];
    atomic_uint displayed;
    atomic_uint dropped;
    atomic_uint render_us;
    atomic_uint decode_us;
    atomic_uint scale_us;
    atomic_uint lcd_us;
    atomic_uint fps_x100;
    char info_json[384];
    uint32_t rejected;
    bool wifi_initialized;
    bool wifi_started;
} receiver_t;
/* The single application-owned service persists until reboot. HTTP handlers
 * share its context but execute serially on the HTTP server task. */
static receiver_t *service;

/* Button task writes only the atomic mode; HTTP owns all network/display work. */
static const char *scale_name(receiver_t *ctx)
{
    static const char *names[] = {"fit", "zoom", "fill"};
    return names[atomic_load(&ctx->scale_mode) % 3];
}

static void scale_clicked(void *button, void *user_data)
{
    (void)button;
    receiver_t *ctx = user_data;
    unsigned next = (atomic_load(&ctx->scale_mode) + 1) % 3;
    atomic_store(&ctx->scale_mode, next);
    ESP_LOGI(TAG, "screen scale: %s", scale_name(ctx));
}

static void shutter_clicked(void *button, void *argument)
{
    (void)button; (void)argument;
    esp_err_t err = app_shutter_trigger();
    if (err != ESP_OK) ESP_LOGW(TAG, "shutter unavailable; pair Bluetooth first");
}

typedef struct {
    uint8_t *bytes;
    size_t length;
} video_frame_t;

static void render_frames(void *argument)
{
    receiver_t *ctx = argument;
    video_frame_t frame;
    int64_t window = esp_timer_get_time();
    unsigned count = 0;
    for (;;) {
        if (xQueueReceive(ctx->latest_frame, &frame, portMAX_DELAY) != pdTRUE) continue;
        memcpy(frame_display_input(ctx->display), frame.bytes, frame.length);
        xQueueSend(ctx->free_frames, &frame.bytes, portMAX_DELAY);
        int64_t begin = esp_timer_get_time();
        esp_err_t err = frame_display_present(ctx->display, frame.length);
        atomic_store(&ctx->render_us, (unsigned)(esp_timer_get_time() - begin));
        uint32_t decode, scale, lcd;
        frame_display_timing(ctx->display, &decode, &scale, &lcd);
        atomic_store(&ctx->decode_us, decode);
        atomic_store(&ctx->scale_us, scale);
        atomic_store(&ctx->lcd_us, lcd);
        if (err == ESP_OK) { atomic_fetch_add(&ctx->displayed, 1); count++; }
        else ESP_LOGW(TAG, "frame rejected: %s", esp_err_to_name(err));
        int64_t elapsed = esp_timer_get_time() - window;
        if (elapsed >= 2000000) {
            unsigned fps = (unsigned)((uint64_t)count * 100000000 / elapsed);
            atomic_store(&ctx->fps_x100, fps);
            ESP_LOGI(TAG, "actual LCD fps=%u.%02u render_us=%u dropped=%u",
                     fps / 100, fps % 100, atomic_load(&ctx->render_us),
                     atomic_load(&ctx->dropped));
            count = 0;
            window = esp_timer_get_time();
        }
    }
}

static esp_err_t low_latency_socket(httpd_handle_t server, int socket)
{
    (void)server;
    int enabled = 1;
    return setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, &enabled, sizeof(enabled)) == 0
        ? ESP_OK : ESP_FAIL;
}

static esp_err_t capabilities(httpd_req_t *req)
{
    receiver_t *ctx = req->user_ctx;
    httpd_resp_set_hdr(req, "X-Mosaico-Scale", scale_name(ctx));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    snprintf(ctx->info_json, sizeof(ctx->info_json),
        "{\"protocol\":1,\"device\":\"Mosaico-Screen\",\"width\":480,\"height\":480,"
        "\"stream_edge\":240,\"format\":\"image/jpeg\",\"max_frame_bytes\":262144,"
        "\"target_fps\":30,\"displayed\":%u,\"fps_x100\":%u,\"render_us\":%u,\"decode_us\":%u,\"scale_us\":%u,\"lcd_us\":%u,\"dropped\":%u}",
        atomic_load(&ctx->displayed), atomic_load(&ctx->fps_x100),
        atomic_load(&ctx->render_us), atomic_load(&ctx->decode_us),
        atomic_load(&ctx->scale_us), atomic_load(&ctx->lcd_us), atomic_load(&ctx->dropped));
    return httpd_resp_sendstr(req, ctx->info_json);
}

static esp_err_t renderer_busy(httpd_req_t *req)
{
    httpd_resp_set_status(req, "503 Service Unavailable");
    httpd_resp_sendstr(req, "renderer busy");
    return ESP_FAIL; /* May still have unread request bytes. */
}

static esp_err_t receive_frame(httpd_req_t *req)
{
    receiver_t *ctx = req->user_ctx;
    if (req->content_len < 4 || req->content_len > MAX_JPEG_BYTES) {
        ctx->rejected++;
        httpd_resp_set_status(req, "413 Payload Too Large");
        httpd_resp_sendstr(req, "frame must be 4..262144 bytes");
        return ESP_FAIL; /* Close connection with unread body. */
    }
    char content_type[32];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", content_type, sizeof(content_type))
            != ESP_OK || strcmp(content_type, "image/jpeg") != 0) {
        ctx->rejected++;
        httpd_resp_set_status(req, "415 Unsupported Media Type");
        httpd_resp_sendstr(req, "expected image/jpeg");
        return ESP_FAIL;
    }
    uint8_t *input = NULL;
    if (xQueueReceive(ctx->free_frames, &input, pdMS_TO_TICKS(100)) != pdTRUE)
        return renderer_busy(req);
    size_t received = 0;
    int64_t deadline = esp_timer_get_time() + RECEIVE_DEADLINE_US;
    while (received < req->content_len) {
        if (esp_timer_get_time() > deadline) {
            ctx->rejected++;
            xQueueSend(ctx->free_frames, &input, portMAX_DELAY);
            return ESP_FAIL;
        }
        int count = httpd_req_recv(req, (char *)input + received,
                                   req->content_len - received);
        if (count <= 0) {
            ctx->rejected++;
            xQueueSend(ctx->free_frames, &input, portMAX_DELAY);
            return ESP_FAIL;
        }
        received += count;
    }
    video_frame_t frame = {.bytes = input, .length = received};
    video_frame_t old;
    /* One queued frame, one being decoded, one receive buffer. Replace stale
     * queued work rather than growing latency. The worker owns panel access. */
    if (xQueueReceive(ctx->latest_frame, &old, 0) == pdTRUE) {
        xQueueSend(ctx->free_frames, &old.bytes, portMAX_DELAY);
        atomic_fetch_add(&ctx->dropped, 1);
    }
    if (xQueueSend(ctx->latest_frame, &frame, 0) != pdTRUE) {
        xQueueSend(ctx->free_frames, &input, portMAX_DELAY);
        return renderer_busy(req);
    }
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Mosaico-Scale", scale_name(ctx));
    return httpd_resp_sendstr(req, "queued");
}

static void rollback(receiver_t *ctx)
{
    if (ctx->server) httpd_stop(ctx->server);
    for (int i = 0; i < BSP_BUTTON_NUM; ++i)
        if (ctx->buttons[i]) iot_button_delete(ctx->buttons[i]);
    if (ctx->wifi_started) esp_wifi_stop();
    if (ctx->wifi_initialized) esp_wifi_deinit();
    if (ctx->netif) esp_netif_destroy_default_wifi(ctx->netif);
    if (ctx->render_task) vTaskDelete(ctx->render_task);
    if (ctx->free_frames) vQueueDelete(ctx->free_frames);
    if (ctx->latest_frame) vQueueDelete(ctx->latest_frame);
    for (int i = 0; i < 3; ++i) free(ctx->frames[i]);
    frame_display_destroy(ctx->display);
    free(ctx);
}

esp_err_t app_receiver_start(void)
{
    if (service) return ESP_ERR_INVALID_STATE;
    receiver_t *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) return ESP_ERR_NO_MEM;
    atomic_init(&ctx->scale_mode, 0);
    atomic_init(&ctx->displayed, 0);
    atomic_init(&ctx->dropped, 0);
    atomic_init(&ctx->render_us, 0);
    atomic_init(&ctx->decode_us, 0);
    atomic_init(&ctx->scale_us, 0);
    atomic_init(&ctx->lcd_us, 0);
    atomic_init(&ctx->fps_x100, 0);
    int button_count = 0;
    esp_err_t err = bsp_iot_button_create(ctx->buttons, &button_count, BSP_BUTTON_NUM);
    if (err != ESP_OK) goto fail;
    err = iot_button_register_cb(ctx->buttons[BSP_BUTTON_AI], BUTTON_SINGLE_CLICK,
                                NULL, scale_clicked, ctx);
    if (err != ESP_OK) goto fail;
    err = iot_button_register_cb(ctx->buttons[BSP_BUTTON_AI], BUTTON_DOUBLE_CLICK,
                                NULL, shutter_clicked, NULL);
    if (err != ESP_OK) goto fail;
    err = frame_display_create(&ctx->display);
    if (err != ESP_OK) goto fail;
    err = esp_netif_init();
    if (err != ESP_OK) goto fail;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) goto fail;
    ctx->netif = esp_netif_create_default_wifi_ap();
    if (!ctx->netif) { err = ESP_ERR_NO_MEM; goto fail; }
    ctx->init = (wifi_init_config_t)WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&ctx->init);
    if (err != ESP_OK) goto fail;
    ctx->wifi_initialized = true;
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err != ESP_OK) goto fail;
    memcpy(ctx->wifi.ap.ssid, WIFI_SSID, sizeof(WIFI_SSID));
    memcpy(ctx->wifi.ap.password, WIFI_PASSWORD, sizeof(WIFI_PASSWORD));
    ctx->wifi.ap.ssid_len = sizeof(WIFI_SSID) - 1;
    ctx->wifi.ap.channel = WIFI_CHANNEL;
    ctx->wifi.ap.max_connection = 1;
    ctx->wifi.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ctx->wifi.ap.pmf_cfg.capable = true;
    err = esp_wifi_set_mode(WIFI_MODE_AP);
    if (err != ESP_OK) goto fail;
    err = esp_wifi_set_config(WIFI_IF_AP, &ctx->wifi);
    if (err != ESP_OK) goto fail;
    err = esp_wifi_start();
    if (err != ESP_OK) goto fail;
    ctx->wifi_started = true;
    err = esp_wifi_set_ps(WIFI_PS_NONE);
    if (err != ESP_OK) goto fail;
    ctx->free_frames = xQueueCreate(3, sizeof(uint8_t *));
    ctx->latest_frame = xQueueCreate(1, sizeof(video_frame_t));
    if (!ctx->free_frames || !ctx->latest_frame) { err = ESP_ERR_NO_MEM; goto fail; }
    for (int i = 0; i < 3; ++i) {
        ctx->frames[i] = malloc(MAX_JPEG_BYTES);
        if (!ctx->frames[i]) { err = ESP_ERR_NO_MEM; goto fail; }
        xQueueSend(ctx->free_frames, &ctx->frames[i], 0);
    }
    ctx->http = (httpd_config_t)HTTPD_DEFAULT_CONFIG();
    ctx->http.open_fn = low_latency_socket;
    ctx->http.server_port = HTTP_PORT;
    ctx->http.stack_size = 8192;
    ctx->http.recv_wait_timeout = 2;
    ctx->http.send_wait_timeout = 2;
    ctx->http.max_open_sockets = 3;
    ctx->http.lru_purge_enable = true;
    err = httpd_start(&ctx->server, &ctx->http);
    if (err != ESP_OK) goto fail;
    const httpd_uri_t info = {.uri = "/info", .method = HTTP_GET,
        .handler = capabilities, .user_ctx = ctx};
    const httpd_uri_t frame = {.uri = "/frame", .method = HTTP_POST,
        .handler = receive_frame, .user_ctx = ctx};
    err = httpd_register_uri_handler(ctx->server, &info);
    if (err != ESP_OK) goto fail;
    err = httpd_register_uri_handler(ctx->server, &frame);
    if (err != ESP_OK) goto fail;
    if (xTaskCreate(render_frames, "screen_render", 6144, ctx, 5,
                    &ctx->render_task) != pdPASS) { err = ESP_ERR_NO_MEM; goto fail; }
    service = ctx;
    ESP_LOGI(TAG, "Ready: SSID=%s http://192.168.4.1:%d", WIFI_SSID, HTTP_PORT);
    return ESP_OK;
fail:
    rollback(ctx);
    return err;
}
