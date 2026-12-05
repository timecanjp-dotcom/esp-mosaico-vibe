#include "recorder_playback.h"
#include "recorder_wav.h"

#include "bsp/audio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>

enum {
    BLOCK_CODES = RECORDER_WAV_RATE / 100,
    STEREO_SAMPLES_PER_CODE = RECORDER_INPUT_RATE / RECORDER_WAV_RATE * 2
};
_Static_assert((int)BLOCK_CODES >= (int)RECORDER_WAV_HEADER_SIZE, "Playback buffer must fit the WAV header");

static esp_err_t playback(FILE *file, unsigned volume, recorder_playback_control_t *control,
                          const recorder_pcm_output_t *output)
{
    if (!file || !control || volume > 100) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t encoded[BLOCK_CODES];
    if (fseek(file, 0, SEEK_SET) != 0
        || fread(encoded, 1, RECORDER_WAV_HEADER_SIZE, file) != RECORDER_WAV_HEADER_SIZE) {
        return ESP_FAIL;
    }
    uint32_t remaining = recorder_wav_data_size(encoded);
    if (!remaining || fseek(file, 0, SEEK_END) != 0
        || ftell(file) != (long)(RECORDER_WAV_HEADER_SIZE + remaining + (remaining & 1u))
        || fseek(file, RECORDER_WAV_HEADER_SIZE, SEEK_SET) != 0) {
        return ESP_FAIL;
    }
    const unsigned total = remaining;
    atomic_store(&control->total_samples, total);
    if (atomic_load(&control->stop)) {
        return ESP_OK;
    }

    int16_t *samples = malloc(BLOCK_CODES * STEREO_SAMPLES_PER_CODE * sizeof(*samples));
    if (!samples) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t result = ESP_OK;
    esp_codec_dev_handle_t speaker = NULL;
    bool speaker_open = false;
    unsigned queue_codes;
    if (output) {
        queue_codes = (output->buffer_ms * RECORDER_WAV_RATE + 999u) / 1000u;
    } else {
        speaker = bsp_audio_codec_speaker_init();
        esp_codec_dev_sample_info_t format = {
            .sample_rate = RECORDER_INPUT_RATE,
            .bits_per_sample = 16,
            .channel = 2,
        };
        const i2s_chan_config_t dma = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
        queue_codes = (dma.dma_desc_num * dma.dma_frame_num * RECORDER_WAV_RATE +
                       RECORDER_INPUT_RATE - 1u) / RECORDER_INPUT_RATE;
        speaker_open = speaker && esp_codec_dev_open(speaker, &format) == ESP_CODEC_DEV_OK;
        if (!speaker_open || esp_codec_dev_set_out_vol(speaker, (int)volume) != ESP_CODEC_DEV_OK) {
            result = ESP_FAIL;
        }
    }

    while (result == ESP_OK && remaining && !atomic_load(&control->stop)) {
        size_t count = remaining < BLOCK_CODES ? remaining : BLOCK_CODES;
        if (fread(encoded, 1, count, file) != count) {
            result = ESP_FAIL;
            break;
        }
        recorder_decode(encoded, count, samples);
        if (atomic_load(&control->stop)) break;
        size_t bytes = count * STEREO_SAMPLES_PER_CODE * sizeof(*samples);
        if (output) {
            result = output->write(output->context, samples, bytes, volume);
        } else if (esp_codec_dev_write(speaker, samples, bytes) != ESP_CODEC_DEV_OK) {
            result = ESP_FAIL;
        }
        if (result == ESP_OK) {
            remaining -= (uint32_t)count;
            unsigned submitted = total - remaining;
            if (submitted > queue_codes) {
                atomic_store(&control->position_samples, submitted - queue_codes);
            }
        }
    }

    if (!output && result == ESP_OK && !remaining && !atomic_load(&control->stop)) {
        /* A blocking I2S write can return before the DAC plays the queue. */
        unsigned queue_ms = (queue_codes * 1000u + RECORDER_WAV_RATE - 1u) / RECORDER_WAV_RATE;
        vTaskDelay(pdMS_TO_TICKS(queue_ms) + 1);
        if (!atomic_load(&control->stop)) atomic_store(&control->position_samples, total);
    }
    if (speaker_open && esp_codec_dev_close(speaker) != ESP_CODEC_DEV_OK) {
        result = ESP_FAIL;
    }
    free(samples);
    return result;
}

esp_err_t recorder_play_wav(FILE *file, unsigned volume, recorder_playback_control_t *control,
                            const recorder_pcm_output_t *output)
{
    esp_err_t result = playback(file, volume, control, output);
    if (output) {
        unsigned total = control ? atomic_load(&control->total_samples) : 0;
        bool finished = result == ESP_OK && total && !atomic_load(&control->stop);
        output->close(output->context, finished);
        if (finished && !atomic_load(&control->stop)) atomic_store(&control->position_samples, total);
    }
    return result;
}
