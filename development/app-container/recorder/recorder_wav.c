#include "recorder_wav.h"
#include <string.h>

static uint8_t mulaw(int32_t sample)
{
    unsigned sign = sample < 0 ? 0x80 : 0;
    unsigned magnitude = (unsigned)(sample < 0 ? -sample : sample);
    if (magnitude > 32635) {
        magnitude = 32635;
    }
    magnitude += 132;
    unsigned exponent = 0;
    for (unsigned limit = 256; magnitude >= limit; limit <<= 1) {
        ++exponent;
    }
    unsigned mantissa = (magnitude >> (exponent + 3)) & 15;
    return (uint8_t)~(sign | (exponent << 4) | mantissa);
}

size_t recorder_encode(recorder_downmix_t *state, const int16_t *pcm,
                       size_t stereo_frames, unsigned slot, uint8_t *output)
{
    const unsigned ratio = RECORDER_INPUT_RATE / RECORDER_WAV_RATE;
    size_t produced = 0;
    for (size_t frame = 0; frame < stereo_frames; ++frame) {
        state->sum += pcm[frame * RECORDER_INPUT_CHANNELS + slot];
        if (++state->frames == ratio) {
            output[produced++] = mulaw(state->sum / (int32_t)ratio);
            state->sum = 0;
            state->frames = 0;
        }
    }
    return produced;
}

static void le32(uint8_t *target, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) {
        target[i] = (uint8_t)(value >> (8 * i));
    }
}

void recorder_wav_header(uint8_t header[RECORDER_WAV_HEADER_SIZE], uint32_t data_bytes)
{
    const uint8_t format[RECORDER_WAV_HEADER_SIZE] = {
        'R','I','F','F', 0,0,0,0, 'W','A','V','E',
        'f','m','t',' ', 18,0,0,0, 7,0, 1,0, 0,0,0,0, 0,0,0,0, 1,0, 8,0, 0,0,
        'f','a','c','t', 4,0,0,0, 0,0,0,0,
        'd','a','t','a', 0,0,0,0
    };
    memcpy(header, format, sizeof(format));
    le32(header + 4, RECORDER_WAV_HEADER_SIZE - 8 + data_bytes + (data_bytes & 1));
    le32(header + 24, RECORDER_WAV_RATE);
    le32(header + 28, RECORDER_WAV_RATE);
    le32(header + 46, data_bytes);
    le32(header + 54, data_bytes);
}

uint32_t recorder_wav_data_size(const uint8_t header[RECORDER_WAV_HEADER_SIZE])
{
    uint32_t bytes = 0;
    for (unsigned i = 0; i < 4; ++i) {
        bytes |= (uint32_t)header[54 + i] << (8 * i);
    }
    if (bytes == 0 || bytes > RECORDER_MAX_DATA) {
        return 0;
    }
    uint8_t expected[RECORDER_WAV_HEADER_SIZE];
    recorder_wav_header(expected, bytes);
    return memcmp(header, expected, sizeof(expected)) == 0 ? bytes : 0;
}

void recorder_decode(const uint8_t *encoded, size_t sample_count, int16_t *stereo)
{
    const unsigned samples_per_code = RECORDER_INPUT_RATE / RECORDER_WAV_RATE * 2;
    for (size_t i = 0; i < sample_count; ++i) {
        unsigned code = (uint8_t)~encoded[i];
        int32_t magnitude = (int32_t)(((code & 15u) * 8u + 132u) << ((code >> 4) & 7u)) - 132;
        int16_t sample = (int16_t)((code & 128u) ? -magnitude : magnitude);
        for (unsigned j = 0; j < samples_per_code; ++j) {
            *stereo++ = sample;
        }
    }
}
