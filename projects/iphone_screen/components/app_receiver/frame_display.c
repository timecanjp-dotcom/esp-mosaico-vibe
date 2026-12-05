#include "frame_display.h"
#include "jpeg_frame.h"
#include "rgb565_expand.h"
#include "esp_timer.h"
#include <stdlib.h>
#include <string.h>
#include "bsp/display.h"
#include "driver/jpeg_decode.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define RGB_BYTES (SCREEN_EDGE * SCREEN_EDGE * 2)
#define LCD_WAIT_MS 2000

/* One HTTP task owns all pixel buffers. The panel ISR only gives dma_done. */
struct frame_display {
    esp_lcd_panel_handle_t panel;
    jpeg_decoder_handle_t decoder;
    SemaphoreHandle_t dma_done;
    uint8_t *input;
    uint8_t *rgb;
    size_t rgb_capacity;
    unsigned source_edge;
    uint32_t decode_us;
    uint32_t scale_us;
    uint32_t lcd_us;
    bool panel_busy;
    bool failed;
};

static bool transfer_done(esp_lcd_panel_io_handle_t io,
                          esp_lcd_panel_io_event_data_t *event, void *context)
{
    (void)io;
    (void)event;
    frame_display_t *display = context;
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(display->dma_done, &wake);
    return wake == pdTRUE;
}

static esp_err_t show_rgb(frame_display_t *display)
{
    int64_t begin = esp_timer_get_time();
    if (display->source_edge == 240)
        rgb565_expand2x((uint16_t *)display->rgb, 240);
    display->scale_us = (uint32_t)(esp_timer_get_time() - begin);
    begin = esp_timer_get_time();
    /* Match the same-board USB display example: submit one full frame.
     * Pinned esp_lcd splits it into bus-sized DMA transactions internally,
     * keeps CS asserted between chunks and calls us only after the last one.
     * The BSP keeps PSRAM direct DMA disabled, so the SPI driver stages its
     * queued chunks in internal DMA memory; no upstream BSP changes needed. */
    xSemaphoreTake(display->dma_done, 0);
    display->panel_busy = true;
    esp_err_t err = esp_lcd_panel_draw_bitmap(display->panel, 0, 0,
                                             SCREEN_EDGE, SCREEN_EDGE, display->rgb);
    if (err != ESP_OK) {
        /* A partial queue may still own RGB memory: retain until reboot. */
        display->failed = true;
        return err;
    }
    if (xSemaphoreTake(display->dma_done, pdMS_TO_TICKS(LCD_WAIT_MS)) != pdTRUE) {
        display->failed = true;
        return ESP_ERR_TIMEOUT;
    }
    display->panel_busy = false;
    display->lcd_us = (uint32_t)(esp_timer_get_time() - begin);
    return ESP_OK;
}

void frame_display_timing(frame_display_t *d, uint32_t *decode, uint32_t *scale, uint32_t *lcd)
{
    *decode = d->decode_us;
    *scale = d->scale_us;
    *lcd = d->lcd_us;
}

esp_err_t frame_display_create(frame_display_t **out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = NULL;
    frame_display_t *d = calloc(1, sizeof(*d));
    if (!d) return ESP_ERR_NO_MEM;
    esp_err_t err = ESP_ERR_NO_MEM;
    d->dma_done = xSemaphoreCreateBinary();
    if (!d->dma_done) goto fail;
    size_t input_capacity;
    const jpeg_decode_memory_alloc_cfg_t in_cfg = {
        .buffer_direction = JPEG_DEC_ALLOC_INPUT_BUFFER};
    const jpeg_decode_memory_alloc_cfg_t out_cfg = {
        .buffer_direction = JPEG_DEC_ALLOC_OUTPUT_BUFFER};
    d->input = jpeg_alloc_decoder_mem(MAX_JPEG_BYTES, &in_cfg, &input_capacity);
    d->rgb = jpeg_alloc_decoder_mem(RGB_BYTES, &out_cfg, &d->rgb_capacity);
    if (!d->input || !d->rgb || input_capacity < MAX_JPEG_BYTES ||
            d->rgb_capacity < RGB_BYTES) goto fail;
    const jpeg_decode_engine_cfg_t jpeg_cfg = {.timeout_ms = 1000};
    err = jpeg_new_decoder_engine(&jpeg_cfg, &d->decoder);
    if (err != ESP_OK) goto fail;
    const bsp_display_config_t lcd_cfg = BSP_DISPLAY_DEFAULT_CONFIG();
    err = bsp_display_new(&lcd_cfg, &d->panel);
    if (err != ESP_OK) goto fail;
    const esp_lcd_panel_io_callbacks_t callbacks = {.on_color_trans_done = transfer_done};
    err = esp_lcd_panel_io_register_event_callbacks(bsp_display_get_panel_io(), &callbacks, d);
    if (err != ESP_OK) goto fail;
    d->source_edge = SCREEN_EDGE;
    memset(d->rgb, 0, RGB_BYTES);
    /* A small blue square is the initial waiting indicator. No GSP or LVGL
     * task may access the panel while this raw video renderer owns it. */
    for (int y = 224; y < 256; ++y) {
        for (int x = 224; x < 256; ++x) {
            size_t p = (y * SCREEN_EDGE + x) * 2;
            d->rgb[p + 1] = 0x1f; /* Blue 0x001f in LCD wire order. */
        }
    }
    err = show_rgb(d);
    if (err != ESP_OK) goto fail;
    *out = d;
    return ESP_OK;
fail:
    frame_display_destroy(d);
    return err;
}

uint8_t *frame_display_input(frame_display_t *d)
{
    return d ? d->input : NULL;
}

esp_err_t frame_display_present(frame_display_t *d, size_t length)
{
    if (!d || d->failed) return ESP_ERR_INVALID_STATE;
    if (!jpeg_frame_valid(d->input, length)) return ESP_ERR_INVALID_ARG;
    jpeg_decode_picture_info_t info;
    esp_err_t err = jpeg_decoder_get_info(d->input, length, &info);
    if (err != ESP_OK) return err;
    /* Fixed 480-square canvas is 16-pixel aligned, avoiding padded stride
     * ambiguity and malicious headers requesting oversized decoder output. */
    if (info.width != info.height || (info.width != 240 && info.width != SCREEN_EDGE))
        return ESP_ERR_INVALID_SIZE;
    const jpeg_decode_cfg_t cfg = {
        .output_format = JPEG_DECODE_OUT_FORMAT_RGB565,
        .rgb_order = JPEG_DEC_RGB_ELEMENT_ORDER_RGB,
        .conv_std = JPEG_YUV_RGB_CONV_STD_BT601,
    };
    int64_t decode_begin = esp_timer_get_time();
    uint32_t decoded_size = 0;
    err = jpeg_decoder_process(d->decoder, &cfg, d->input, length,
                              d->rgb, d->rgb_capacity, &decoded_size);
    d->decode_us = (uint32_t)(esp_timer_get_time() - decode_begin);
    if (err != ESP_OK) return err;
    if (decoded_size != info.width * info.height * 2) return ESP_ERR_INVALID_SIZE;
    d->source_edge = info.width;
    return show_rgb(d);
}

void frame_display_destroy(frame_display_t *d)
{
    if (!d) return;
    /* A stuck DMA requires reboot; leaking this one context is safer than a
     * use-after-free in an ISR or freeing a live DMA buffer. */
    if (d->panel_busy) return;
    if (d->panel) {
        const esp_lcd_panel_io_callbacks_t callbacks = {0};
        esp_lcd_panel_io_register_event_callbacks(bsp_display_get_panel_io(), &callbacks, NULL);
        esp_lcd_panel_del(d->panel);
    }
    if (d->decoder) jpeg_del_decoder_engine(d->decoder);
    if (d->dma_done) vSemaphoreDelete(d->dma_done);
    free(d->input);
    free(d->rgb);
    free(d);
}
