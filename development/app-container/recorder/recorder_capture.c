#include "recorder_capture.h"
#include "recorder_wav.h"

#include "bsp/audio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include <stdbool.h>
#include <stdlib.h>

enum {
    INPUT_FRAMES = RECORDER_INPUT_RATE / 100,
    OUTPUT_BYTES = RECORDER_WAV_RATE / 100,
    MICROPHONE_GAIN_DB = 30,
    PAUSED_POLL_MS = 20,
    MICROPHONE_WARMUP_BLOCKS = 8,
    WRITE_BYTES = 4096,
    BUFFER_BYTES = 32768
};

typedef struct {
    FILE *file;
    StreamBufferHandle_t stream;
    SemaphoreHandle_t finished;
    uint8_t *block;
    atomic_bool done, failed;
} recording_writer_t;

static void write_recording(void *argument)
{
    recording_writer_t *writer = argument;
    size_t pending = 0;
    while (!atomic_load(&writer->done) || !xStreamBufferIsEmpty(writer->stream)) {
        pending += xStreamBufferReceive(writer->stream, writer->block + pending,
                                        WRITE_BYTES - pending, pdMS_TO_TICKS(20));
        if (pending == WRITE_BYTES) {
            if (fwrite(writer->block, 1, pending, writer->file) != pending) {
                atomic_store(&writer->failed, true);
                break;
            }
            pending = 0;
        }
    }
    if (!atomic_load(&writer->failed) && pending &&
        fwrite(writer->block, 1, pending, writer->file) != pending) {
        atomic_store(&writer->failed, true);
    }
    xSemaphoreGive(writer->finished);
    vTaskDelete(NULL);
}

esp_err_t recorder_capture_wav(FILE *file, unsigned seconds, unsigned microphone_slot,
                               recorder_capture_control_t *control)
{
    if (!file || !control || !seconds || seconds > RECORDER_MAX_DATA / RECORDER_WAV_RATE
        || microphone_slot >= RECORDER_INPUT_CHANNELS) {
        if (control) {
            atomic_store(&control->state, RECORDER_CAPTURE_FAILED);
        }
        return ESP_ERR_INVALID_ARG;
    }

    const unsigned target_bytes = seconds * RECORDER_WAV_RATE;
    const size_t input_bytes = INPUT_FRAMES * RECORDER_INPUT_CHANNELS * sizeof(int16_t);
    int16_t *input = malloc(input_bytes);
    if (!input) {
        atomic_store(&control->state, RECORDER_CAPTURE_FAILED);
        return ESP_ERR_NO_MEM;
    }

    uint8_t header[RECORDER_WAV_HEADER_SIZE];
    recorder_wav_header(header, 0);
    esp_err_t result = ESP_FAIL;
    esp_codec_dev_handle_t microphone = NULL;
    bool microphone_open = false;
    unsigned written = 0;
    unsigned warmup = 0;
    int64_t active_since = 0;
    int64_t active_us = 0;
    unsigned slow_reads = 0;
    bool writer_started = false;
    StaticStreamBuffer_t stream_storage;
    StaticSemaphore_t finished_storage;
    uint8_t *write_memory = NULL;
    recording_writer_t writer = {.file = file};
    atomic_init(&writer.done, false);
    atomic_init(&writer.failed, false);
    if (fwrite(header, 1, sizeof(header), file) != sizeof(header)) {
        goto cleanup;
    }

    microphone = bsp_audio_codec_microphone_init();
    if (!microphone) {
        goto cleanup;
    }
    write_memory = heap_caps_malloc(BUFFER_BYTES + 1 + WRITE_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!write_memory) {
        result = ESP_ERR_NO_MEM;
        goto cleanup;
    }
    writer.stream = xStreamBufferCreateStatic(BUFFER_BYTES + 1, 1, write_memory, &stream_storage);
    writer.finished = xSemaphoreCreateBinaryStatic(&finished_storage);
    writer.block = write_memory + BUFFER_BYTES + 1;
    if (!writer.stream || !writer.finished ||
        xTaskCreate(write_recording, "record_writer", 4096, &writer, tskIDLE_PRIORITY + 3, NULL) != pdPASS) {
        result = ESP_ERR_NO_MEM;
        goto cleanup;
    }
    writer_started = true;
    esp_codec_dev_sample_info_t format = {
        .sample_rate = RECORDER_INPUT_RATE,
        .bits_per_sample = 16,
        .channel = RECORDER_INPUT_CHANNELS,
    };
    uint8_t output[OUTPUT_BYTES];
    recorder_downmix_t downmix = {0};
    while (written < target_bytes && !atomic_load(&writer.failed)) {
        unsigned command = atomic_load(&control->command);
        if (command == RECORDER_CAPTURE_STOP) {
            break;
        }
        if (command == RECORDER_CAPTURE_PAUSE) {
            if (active_since) {
                active_us += esp_timer_get_time() - active_since;
                active_since = 0;
            }
            if (microphone_open) {
                microphone_open = false;
                if (esp_codec_dev_close(microphone) != ESP_CODEC_DEV_OK) {
                    goto cleanup;
                }
            }
            atomic_store(&control->state, RECORDER_CAPTURE_PAUSED);
            vTaskDelay(pdMS_TO_TICKS(PAUSED_POLL_MS) + 1);
            continue;
        }
        if (!microphone_open) {
            if (esp_codec_dev_open(microphone, &format) != ESP_CODEC_DEV_OK) {
                goto cleanup;
            }
            microphone_open = true;
            if (esp_codec_dev_set_in_gain(microphone, MICROPHONE_GAIN_DB) != ESP_CODEC_DEV_OK) {
                goto cleanup;
            }
            warmup = MICROPHONE_WARMUP_BLOCKS;
        }
        int64_t read_started = esp_timer_get_time();
        if (esp_codec_dev_read(microphone, input, input_bytes) != ESP_CODEC_DEV_OK) {
            goto cleanup;
        }
        if (atomic_load(&control->command) != RECORDER_CAPTURE_RECORD) {
            continue;
        }
        if (warmup) {
            if (--warmup == 0) {
                active_since = esp_timer_get_time();
                atomic_store(&control->state, RECORDER_CAPTURE_RECORDING);
            }
            continue;
        }
        if (esp_timer_get_time() - read_started > 25000) ++slow_reads;
        size_t count = recorder_encode(&downmix, input, INPUT_FRAMES, microphone_slot, output);
        if (xStreamBufferSend(writer.stream, output, count, 0) != count) {
            ESP_LOGW("recorder", "WAV storage queue overflow at %u samples", written);
            goto cleanup;
        }
        written += (unsigned)count;
        atomic_store(&control->samples, written);
    }

    if (active_since) active_us += esp_timer_get_time() - active_since;
    if (written == 0) {
        result = ESP_ERR_INVALID_STATE;
        goto cleanup;
    }
    if (microphone_open) {
        microphone_open = false;
        if (esp_codec_dev_close(microphone) != ESP_CODEC_DEV_OK) {
            goto cleanup;
        }
    }
    atomic_store(&writer.done, true);
    xSemaphoreTake(writer.finished, portMAX_DELAY);
    writer_started = false;
    if (atomic_load(&writer.failed)) goto cleanup;
    recorder_wav_header(header, written);
    if (fseek(file, 0, SEEK_SET) == 0
        && fwrite(header, 1, sizeof(header), file) == sizeof(header)
        && fflush(file) == 0) {
        result = ESP_OK;
        ESP_LOGI("recorder", "WAV captured: %u ms, active %lld ms, %u slow reads",
                 written / (RECORDER_WAV_RATE / 1000u), (long long)(active_us / 1000), slow_reads);
    }

cleanup:
    if (microphone_open) {
        (void)esp_codec_dev_close(microphone);
    }
    if (writer_started) {
        atomic_store(&writer.done, true);
        xSemaphoreTake(writer.finished, portMAX_DELAY);
    }
    if (writer.stream) vStreamBufferDelete(writer.stream);
    if (writer.finished) vSemaphoreDelete(writer.finished);
    free(write_memory);
    free(input);
    atomic_store(&control->state, result == ESP_OK ? RECORDER_CAPTURE_FINISHED : RECORDER_CAPTURE_FAILED);
    return result;
}
