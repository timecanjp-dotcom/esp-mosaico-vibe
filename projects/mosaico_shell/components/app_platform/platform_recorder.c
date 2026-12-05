#include "platform_internal.h"
#include "app_storage.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "psa/crypto.h"
#include "esp_littlefs.h"
#include "freertos/task.h"
#include "mosaico_app_v2.h"
#include "mosaico_hotspot.h"
#include "recorder_capture.h"
#include "recorder_filename.h"
#include "recorder_playback.h"
#ifdef CONFIG_BT_A2DP_ENABLE
#include "app_headphones.h"
#endif
#include "recorder_subtitles.h"
#include "recorder_wav.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define RECORDINGS_DIRECTORY APP_STORAGE_ROOT "/voice_recorder/data"
enum { RECORDINGS_LIMIT = 32, RESERVE_BYTES = 1024 * 1024, MAX_CODE_FAILURES = 12,
       SHARE_TIMEOUT_SECONDS = 60 };
typedef enum { SESSION_NONE, SESSION_RECORD, SESSION_PLAY } session_kind_t;

typedef struct {
    mosaico_recording info;
    char stem[RECORDER_FILE_STEM_BYTES];
} recording_entry_t;

struct platform_recorder {
    recording_entry_t entries[RECORDINGS_LIMIT];
    uint32_t count, next_id, latest_legacy;
    unsigned max_seconds;
    session_kind_t kind;
    uint32_t terminal;
    atomic_bool done;
    atomic_bool share_stopping;
    bool sharing;
    uint32_t share_bytes, share_duration;
    uint8_t *subtitles;
    size_t subtitle_bytes, current_caption;
    char caption_text[RECORDER_CAPTION_BYTES + 1];
    char share_code[7];
    unsigned code_failures;
    char share_hash[65];
    recorder_capture_control_t capture;
    recorder_playback_control_t playback;
    esp_err_t result;
    FILE *file;
    char stem[RECORDER_FILE_STEM_BYTES];
    char path[sizeof(RECORDINGS_DIRECTORY) + RECORDER_FILE_STEM_BYTES + 5];
    char staging[sizeof(RECORDINGS_DIRECTORY) + RECORDER_FILE_STEM_BYTES + 5];
};

static void recording_path(char *buffer, size_t size, const char *stem, const char *extension)
{
    snprintf(buffer, size, RECORDINGS_DIRECTORY "/%s.%s", stem, extension);
}

static uint32_t legacy_id(const char *name, size_t length)
{
    if (length != 12 || strncmp(name, "REC_", 4)) {
        return 0;
    }
    for (unsigned i = 4; i < 12; ++i) {
        char c = name[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return 0;
        }
    }
    return (uint32_t)strtoul(name + 4, NULL, 16);
}

static uint32_t read_wav_header(FILE *file)
{
    uint8_t header[RECORDER_WAV_HEADER_SIZE];
    return fread(header, 1, sizeof(header), file) == sizeof(header) ? recorder_wav_data_size(header) : 0;
}

static void insert(platform_recorder_t *session, const char *stem, uint32_t samples)
{
    bool dated = stem[0] != 'R';
    unsigned i = 0;
    while (i < session->count) {
        const char *existing = session->entries[i].stem;
        bool existing_dated = existing[0] != 'R';
        if (dated != existing_dated ? dated : strcmp(stem, existing) > 0) {
            break;
        }
        ++i;
    }
    if (i >= RECORDINGS_LIMIT) {
        return;
    }
    if (session->count < RECORDINGS_LIMIT) {
        ++session->count;
    }
    recording_entry_t *entry = &session->entries[i];
    size_t trailing = session->count - i - 1;
    if (trailing != 0) {
        memmove(entry + 1, entry, trailing * sizeof(*entry));
    }
    entry->info = (mosaico_recording){
        ++session->next_id, samples / 8, RECORDER_WAV_HEADER_SIZE + samples + (samples & 1u)
    };
    strcpy(entry->stem, stem);
}

static uint32_t recording_index(const platform_recorder_t *session, uint32_t id)
{
    uint32_t index = 0;
    while (index < session->count && session->entries[index].info.id != id) {
        ++index;
    }
    return index;
}

static esp_err_t scan(platform_recorder_t *session)
{
    if (mkdir(RECORDINGS_DIRECTORY, 0700) != 0 && errno != EEXIST) {
        return ESP_FAIL;
    }
    DIR *directory = opendir(RECORDINGS_DIRECTORY);
    if (!directory) {
        return ESP_FAIL;
    }
    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL) {
        const char *extension = strrchr(entry->d_name, '.');
        if (!extension) {
            continue;
        }
        size_t length = (size_t)(extension - entry->d_name);
        uint32_t id = legacy_id(entry->d_name, length);
        if (id > session->latest_legacy) {
            session->latest_legacy = id;
        }
        if (strcmp(extension, ".wav") || (!id && !recorder_is_timestamp_name(entry->d_name, length))) {
            continue;
        }
        memcpy(session->stem, entry->d_name, length);
        session->stem[length] = 0;
        recording_path(session->path, sizeof(session->path), session->stem, "wav");
        FILE *file = fopen(session->path, "rb");
        if (file) {
            uint32_t samples = read_wav_header(file);
            if (samples && fseek(file, 0, SEEK_END) == 0
                && ftell(file) == (long)(RECORDER_WAV_HEADER_SIZE + samples + (samples & 1u))) {
                insert(session, session->stem, samples);
            }
            fclose(file);
        }
    }
    closedir(directory);
    return ESP_OK;
}

static platform_recorder_t *get_session(app_platform_t *platform)
{
    if (platform->closing || strcmp(platform->foreground_id, "voice_recorder")) {
        return NULL;
    }
    if (!platform->recorder) {
        platform_recorder_t *session = calloc(1, sizeof(*session));
        if (!session) {
            platform_error(platform, "recorder session", ESP_ERR_NO_MEM);
            return NULL;
        }
        atomic_init(&session->done, false);
        atomic_init(&session->share_stopping, true);
        atomic_init(&session->capture.command, RECORDER_CAPTURE_STOP);
        atomic_init(&session->capture.state, RECORDER_CAPTURE_FINISHED);
        atomic_init(&session->capture.samples, 0);
        atomic_init(&session->playback.stop, true);
        atomic_init(&session->playback.position_samples, 0);
        atomic_init(&session->playback.total_samples, 0);
        if (scan(session) != ESP_OK) {
            free(session);
            platform_error(platform, "recorder catalog", ESP_FAIL);
            return NULL;
        }
        platform->recorder = session;
    }
    return platform->recorder;
}

#ifdef CONFIG_BT_A2DP_ENABLE
static esp_err_t headphones_write(void *context, const void *pcm, size_t bytes, unsigned volume)
{
    return app_headphones_write(context, pcm, bytes, RECORDER_INPUT_RATE, 2, volume);
}

static void headphones_close(void *context, bool drain)
{
    (void)context;
    app_headphones_close(drain);
}
#endif

static void audio_task(void *context)
{
    platform_recorder_t *s = context;
    FILE *file = s->file;
    esp_err_t result;
    if (s->kind == SESSION_RECORD) {
        result = recorder_capture_wav(file, s->max_seconds, 0, &s->capture);
        if (result == ESP_OK && fsync(fileno(file)) != 0) {
            result = ESP_FAIL;
        }
    } else {
        const recorder_pcm_output_t *output = NULL;
#ifdef CONFIG_BT_A2DP_ENABLE
        app_headphones_pcm_t headphones;
        recorder_pcm_output_t sink = {
            .context = &headphones, .write = headphones_write, .close = headphones_close,
        };
        esp_err_t route = atomic_load(&s->playback.stop) ? ESP_ERR_NOT_FOUND : app_headphones_open(&headphones);
        if (route == ESP_OK) {
            sink.buffer_ms = app_headphones_buffer_ms(&headphones);
            output = &sink;
        }
        if (route == ESP_OK || route == ESP_ERR_NOT_FOUND)
#endif
            result = recorder_play_wav(file, 60, &s->playback, output);
#ifdef CONFIG_BT_A2DP_ENABLE
        else result = route;
#endif
    }
    if (fclose(file) != 0) {
        result = ESP_FAIL;
    }
    if (s->kind == SESSION_RECORD) {
        if (result == ESP_OK && rename(s->staging, s->path) != 0) {
            result = ESP_FAIL;
        }
        if (result != ESP_OK) {
            (void)unlink(s->staging);
        }
    }
    s->result = result;
    atomic_store(&s->done, true);
    vTaskDelete(NULL);
}

static void reap(platform_recorder_t *s)
{
    if (s->kind == SESSION_NONE || !atomic_load(&s->done)) {
        return;
    }
    if (s->kind == SESSION_RECORD && s->result == ESP_OK) {
        uint32_t samples = atomic_load(&s->capture.samples);
        insert(s, s->stem, samples);
    }
    s->terminal = s->result == ESP_OK ? MOSAICO_RECORDER_FINISHED : MOSAICO_RECORDER_ERROR;
    s->kind = SESSION_NONE;
}

static int schedule(platform_recorder_t *s, session_kind_t kind)
{
    s->kind = kind;
    atomic_store(&s->done, false);
    if (xTaskCreate(audio_task, "recorder_audio", 6144, s, 5, NULL) == pdPASS) {
        return MOSAICO_OK;
    }
    fclose(s->file);
    if (kind == SESSION_RECORD) {
        (void)unlink(s->staging);
    }
    s->kind = SESSION_NONE;
    return MOSAICO_ERROR;
}

static int status(void *context, mosaico_recorder_status *out)
{
    platform_recorder_t *s = get_session(context);
    if (!s || !out) {
        return MOSAICO_ERROR;
    }
    reap(s);
    *out = (mosaico_recorder_status){.state = s->terminal, .recordings = s->count};
    if (s->kind == SESSION_RECORD) {
        unsigned captured = atomic_load(&s->capture.state);
        out->state = captured == RECORDER_CAPTURE_PAUSED ? MOSAICO_RECORDER_PAUSED
                     : captured == RECORDER_CAPTURE_STARTING ? MOSAICO_RECORDER_STARTING
                     : MOSAICO_RECORDER_RECORDING;
        out->position_ms = atomic_load(&s->capture.samples) / 8;
    } else if (s->kind == SESSION_PLAY || s->terminal == MOSAICO_RECORDER_FINISHED) {
        if (s->kind == SESSION_PLAY) {
            out->state = MOSAICO_RECORDER_PLAYING;
        }
        out->position_ms = atomic_load(&s->playback.position_samples) / 8;
        out->duration_ms = atomic_load(&s->playback.total_samples) / 8;
    }
    return MOSAICO_OK;
}

static int capacity_seconds(unsigned *limit)
{
    size_t total, used;
    if (esp_littlefs_info("app_store", &total, &used) != ESP_OK || used > total) {
        return MOSAICO_ERROR;
    }
    const size_t reserve = RESERVE_BYTES + RECORDER_WAV_HEADER_SIZE;
    size_t available = total - used;
    *limit = available > reserve ? (unsigned)((available - reserve) / RECORDER_WAV_RATE) : 0;
    return MOSAICO_OK;
}

static int record(void *context)
{
    app_platform_t *platform = context;
    platform_recorder_t *s = get_session(platform);
    if (!s || s->kind != SESSION_NONE || s->sharing || s->count == RECORDINGS_LIMIT || platform->audio || platform->camera) {
        return MOSAICO_ERROR;
    }
    char timestamp[RECORDER_TIMESTAMP_BYTES];
    bool dated = recorder_start_timestamp(time(NULL), timestamp);
    if (capacity_seconds(&s->max_seconds) != MOSAICO_OK || s->max_seconds == 0) {
        return MOSAICO_ERROR;
    }
    s->file = NULL;
    for (unsigned attempt = 1; attempt <= 64; ++attempt) {
        if (dated) {
            if (attempt == 1) {
                strcpy(s->stem, timestamp);
            } else {
                snprintf(s->stem, sizeof(s->stem), "%s-%02u", timestamp, attempt);
            }
        } else {
            if (s->latest_legacy == UINT32_MAX) {
                return MOSAICO_ERROR;
            }
            snprintf(s->stem, sizeof(s->stem), "REC_%08lx", (unsigned long)++s->latest_legacy);
        }
        recording_path(s->path, sizeof(s->path), s->stem, "wav");
        struct stat published;
        if (stat(s->path, &published) == 0) {
            continue;
        }
        if (errno != ENOENT) {
            return MOSAICO_ERROR;
        }
        recording_path(s->staging, sizeof(s->staging), s->stem, "sub");
        if (stat(s->staging, &published) == 0) {
            continue;
        }
        if (errno != ENOENT) {
            return MOSAICO_ERROR;
        }
        recording_path(s->staging, sizeof(s->staging), s->stem, "part");
        int fd = open(s->staging, O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd >= 0) {
            s->file = fdopen(fd, "wb");
            if (!s->file) {
                close(fd);
                (void)unlink(s->staging);
            }
            break;
        }
        if (errno != EEXIST) {
            return MOSAICO_ERROR;
        }
    }
    if (!s->file) {
        return MOSAICO_ERROR;
    }
    atomic_store(&s->capture.command, RECORDER_CAPTURE_RECORD);
    atomic_store(&s->capture.state, RECORDER_CAPTURE_STARTING);
    atomic_store(&s->capture.samples, 0);
    atomic_store(&s->playback.position_samples, 0);
    atomic_store(&s->playback.total_samples, 0);
    return schedule(s, SESSION_RECORD);
}

static int recording_limit_ms(void *context, uint32_t *limit)
{
    platform_recorder_t *s = get_session(context);
    if (!s || !limit) {
        return MOSAICO_ERROR;
    }
    unsigned seconds = 0;
    if (s->kind == SESSION_RECORD) {
        seconds = s->max_seconds;
    } else if (s->count < RECORDINGS_LIMIT && capacity_seconds(&seconds) != MOSAICO_OK) {
        return MOSAICO_ERROR;
    }
    *limit = seconds * 1000u;
    return MOSAICO_OK;
}

static int pause_recording(void *context, uint32_t paused)
{
    platform_recorder_t *s = get_session(context);
    if (!s || s->kind != SESSION_RECORD || paused > 1
        || atomic_load(&s->capture.command) == RECORDER_CAPTURE_STOP) {
        return MOSAICO_ERROR;
    }
    atomic_store(&s->capture.command, paused ? RECORDER_CAPTURE_PAUSE : RECORDER_CAPTURE_RECORD);
    return MOSAICO_OK;
}

static void request_stop(platform_recorder_t *s)
{
    if (s->kind == SESSION_RECORD) {
        atomic_store(&s->capture.command, RECORDER_CAPTURE_STOP);
    } else if (s->kind == SESSION_PLAY) {
        atomic_store(&s->playback.stop, true);
    }
}

static int stop(void *context)
{
    platform_recorder_t *s = get_session(context);
    if (!s) {
        return MOSAICO_ERROR;
    }
    request_stop(s);
    return MOSAICO_OK;
}

static int entry(void *context, uint32_t index, mosaico_recording *out)
{
    platform_recorder_t *s = get_session(context);
    if (!s || !out || index >= s->count) {
        return MOSAICO_ERROR;
    }
    *out = s->entries[index].info;
    return MOSAICO_OK;
}

static int timestamp_name(void *context, uint32_t index, char *out, size_t capacity)
{
    platform_recorder_t *s = get_session(context);
    if (!s || !out || index >= s->count) {
        return MOSAICO_ERROR;
    }
    const char *stem = s->entries[index].stem;
    size_t length = strlen(stem);
    if (length >= capacity || !recorder_is_timestamp_name(stem, length)) {
        return MOSAICO_ERROR;
    }
    memcpy(out, stem, length + 1);
    return MOSAICO_OK;
}

static int remove_recording(void *context, uint32_t id)
{
    app_platform_t *platform = context;
    platform_recorder_t *s = get_session(platform);
    if (!s || !id) {
        return MOSAICO_ERROR;
    }
    reap(s);
    if (s->kind != SESSION_NONE || s->sharing) {
        return MOSAICO_BUSY;
    }
    uint32_t index = recording_index(s, id);
    if (index == s->count) {
        return MOSAICO_ERROR;
    }
    const char *stem = s->entries[index].stem;
    recording_path(s->path, sizeof(s->path), stem, "wav");
    if (unlink(s->path) != 0 && errno != ENOENT) {
        return platform_error(platform, "delete recording", ESP_FAIL);
    }
    recording_path(s->path, sizeof(s->path), stem, "sub");
    if (unlink(s->path) != 0 && errno != ENOENT) {
        (void)platform_error(platform, "delete recording subtitle", ESP_FAIL);
    }
    recording_path(s->path, sizeof(s->path), stem, "spt");
    if (unlink(s->path) != 0 && errno != ENOENT) {
        (void)platform_error(platform, "delete recording subtitle staging", ESP_FAIL);
    }
    --s->count;
    if (index < s->count) {
        memmove(&s->entries[index], &s->entries[index + 1], (s->count - index) * sizeof(s->entries[0]));
    }
    return MOSAICO_OK;
}

static void load_subtitles(platform_recorder_t *s, const char *stem, uint32_t duration)
{
    free(s->subtitles);
    s->subtitles = NULL;
    s->subtitle_bytes = 0;
    s->current_caption = SIZE_MAX;
    char path[sizeof(s->path)];
    recording_path(path, sizeof(path), stem, "sub");
    FILE *file = fopen(path, "rb");
    if (!file) {
        return;
    }
    long bytes = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (bytes > 0 && bytes <= RECORDER_SUBTITLE_BYTES && fseek(file, 0, SEEK_SET) == 0) {
        uint8_t *data = malloc((size_t)bytes);
        if (data && fread(data, 1, (size_t)bytes, file) == (size_t)bytes
            && recorder_subtitles_validate(data, (size_t)bytes, duration)) {
            s->subtitles = data;
            s->subtitle_bytes = (size_t)bytes;
        } else {
            free(data);
        }
    }
    fclose(file);
}

static int caption(void *context, uint16_t bind, uint32_t position)
{
    app_platform_t *p = context;
    platform_recorder_t *s = p->recorder;
    if (!p->scene || !s || !s->subtitles) {
        return MOSAICO_OK;
    }
    char *text = s->caption_text;
    size_t current = recorder_subtitles_at(s->subtitles, s->subtitle_bytes, position, text);
    if (current == s->current_caption) {
        return MOSAICO_OK;
    }
    esp_gsp_err_t result = esp_gsp_set_text(p->ui, bind, text);
    if (result == ESP_GSP_OK) {
        s->current_caption = current;
    }
    return result == ESP_GSP_OK ? MOSAICO_OK : MOSAICO_BUSY;
}

static int play(void *context, uint32_t id)
{
    app_platform_t *platform = context;
    platform_recorder_t *s = get_session(platform);
    if (!s || s->kind != SESSION_NONE || s->sharing || !id || platform->audio || platform->camera) {
        return MOSAICO_ERROR;
    }
    unsigned i = recording_index(s, id);
    if (i == s->count) {
        return MOSAICO_ERROR;
    }
    recording_path(s->path, sizeof(s->path), s->entries[i].stem, "wav");
    s->file = fopen(s->path, "rb");
    if (!s->file) {
        return MOSAICO_ERROR;
    }
    load_subtitles(s, s->entries[i].stem, s->entries[i].info.duration_ms);
    atomic_store(&s->playback.stop, false);
    atomic_store(&s->playback.position_samples, 0);
    atomic_store(&s->playback.total_samples, 0);
    return schedule(s, SESSION_PLAY);
}

static int progress(void *context, uint16_t bind, uint32_t value)
{
    app_platform_t *p = context;
    if (!p->scene || value > 100) {
        return MOSAICO_ERROR;
    }
    esp_gsp_err_t result = esp_gsp_set_value(p->ui, bind, (int32_t)value);
    return result == ESP_GSP_OK ? MOSAICO_OK : result == ESP_GSP_ERR_TIMEOUT ? MOSAICO_BUSY : MOSAICO_ERROR;
}

static bool authorize(httpd_req_t *request, platform_recorder_t *s)
{
    char supplied[sizeof(s->share_code)];
    if (atomic_load(&s->share_stopping) || s->code_failures >= MAX_CODE_FAILURES
        || httpd_req_get_hdr_value_str(request, "X-Mosaico-Code", supplied, sizeof(supplied)) != ESP_OK
        || strcmp(supplied, s->share_code)) {
        if (s->code_failures < MAX_CODE_FAILURES) {
            ++s->code_failures;
        }
        httpd_resp_set_status(request, "403 Forbidden");
        (void)httpd_resp_sendstr(request, "Share code required");
        return false;
    }
    return true;
}

static esp_err_t transfer(httpd_req_t *request, platform_recorder_t *s, bool info)
{
    FILE *file = fopen(s->path, "rb");
    unsigned char *buffer = malloc(4096);
    psa_hash_operation_t hash = psa_hash_operation_init();
    uint8_t digest[32];
    esp_err_t result = ESP_FAIL;
    if (!file || !buffer || (info && (psa_crypto_init() != PSA_SUCCESS || psa_hash_setup(&hash, PSA_ALG_SHA_256) != PSA_SUCCESS))) {
        goto cleanup;
    }
    int64_t deadline = esp_timer_get_time() + SHARE_TIMEOUT_SECONDS * INT64_C(1000000);
    httpd_resp_set_type(request, info ? "application/json" : "audio/wav");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    uint32_t remaining = s->share_bytes;
    while (remaining) {
        if (atomic_load(&s->share_stopping) || esp_timer_get_time() > deadline) {
            goto cleanup;
        }
        size_t count = remaining < 4096 ? remaining : 4096;
        if (fread(buffer, 1, count, file) != count) {
            goto cleanup;
        }
        if (info) {
            if (psa_hash_update(&hash, buffer, count) != PSA_SUCCESS) {
                goto cleanup;
            }
        } else if (httpd_resp_send_chunk(request, (const char *)buffer, count) != ESP_OK) {
            goto cleanup;
        }
        remaining -= (uint32_t)count;
    }
    if (!info) {
        result = httpd_resp_send_chunk(request, NULL, 0);
    } else {
        size_t digest_bytes;
        if (psa_hash_finish(&hash, digest, sizeof(digest), &digest_bytes) != PSA_SUCCESS
            || digest_bytes != sizeof(digest)) {
            goto cleanup;
        }
        static const char hex[] = "0123456789abcdef";
        char text[65];
        for (unsigned i = 0; i < sizeof(digest); ++i) {
            text[i * 2] = hex[digest[i] >> 4];
            text[i * 2 + 1] = hex[digest[i] & 15u];
        }
        text[64] = 0;
        memcpy(s->share_hash, text, sizeof(s->share_hash));
        snprintf((char *)buffer, 4096, "{\"bytes\":%lu,\"sha256\":\"%s\",\"durationMs\":%lu,\"fileName\":\"%s.wav\"}",
                 (unsigned long)s->share_bytes, text, (unsigned long)s->share_duration, s->stem);
        result = httpd_resp_sendstr(request, (const char *)buffer);
    }
cleanup:
    (void)psa_hash_abort(&hash);
    if (file) {
        fclose(file);
    }
    free(buffer);
    return result;
}

static esp_err_t share_info(httpd_req_t *request)
{ return authorize(request,request->user_ctx) ? transfer(request,request->user_ctx,true) : ESP_OK; }
static esp_err_t share_audio(httpd_req_t *request)
{ return authorize(request,request->user_ctx) ? transfer(request,request->user_ctx,false) : ESP_OK; }

bool app_platform_capture_active(const app_platform_t *p)
{ return p->recorder && p->recorder->kind==SESSION_RECORD; }

esp_err_t platform_phone_recording_list(httpd_req_t *request)
{
    struct stat directory;
    httpd_resp_set_type(request,"application/json");
    httpd_resp_set_hdr(request,"Cache-Control","no-store");
    if(stat(RECORDINGS_DIRECTORY,&directory)!=0 && errno==ENOENT)return httpd_resp_sendstr(request,"[]");
    platform_recorder_t *s=calloc(1,sizeof(*s));
    if(!s)return ESP_FAIL;
    esp_err_t error=scan(s);
    if(error==ESP_OK)error=httpd_resp_sendstr_chunk(request,"[");
    for(unsigned i=0;i<s->count && error==ESP_OK;++i) {
        char row[112];
        snprintf(row,sizeof(row),"%s{\"fileName\":\"%s.wav\",\"durationMs\":%lu}",i ? "," : "",
                 s->entries[i].stem,(unsigned long)s->entries[i].info.duration_ms);
        error=httpd_resp_sendstr_chunk(request,row);
    }
    free(s);
    if(error==ESP_OK)error=httpd_resp_sendstr_chunk(request,"]");
    return error==ESP_OK ? httpd_resp_send_chunk(request,NULL,0) : error;
}

static esp_err_t phone_recording(httpd_req_t *request,bool info)
{
    char query[48],name[RECORDER_FILE_STEM_BYTES+4];
    if(httpd_req_get_url_query_str(request,query,sizeof(query))!=ESP_OK
        || httpd_query_key_value(query,"file",name,sizeof(name))!=ESP_OK)
        return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Invalid recording");
    size_t length=strlen(name);
    if(length<=4 || strcmp(name+length-4,".wav"))
        return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Invalid recording");
    length-=4;name[length]=0;
    if(length>=RECORDER_FILE_STEM_BYTES || (!legacy_id(name,length) && !recorder_is_timestamp_name(name,length)))
        return httpd_resp_send_err(request,HTTPD_400_BAD_REQUEST,"Invalid recording");
    platform_recorder_t *s=calloc(1,sizeof(*s));
    if(!s)return ESP_FAIL;
    atomic_init(&s->share_stopping,false);
    memcpy(s->stem,name,length+1);
    recording_path(s->path,sizeof(s->path),s->stem,"wav");
    FILE *file=fopen(s->path,"rb");
    uint32_t samples=file ? read_wav_header(file) : 0;
    uint32_t bytes=RECORDER_WAV_HEADER_SIZE+samples+(samples&1u);
    bool complete=samples && fseek(file,0,SEEK_END)==0 && ftell(file)==(long)bytes;
    if(file)fclose(file);
    s->share_bytes=bytes;s->share_duration=samples/8;
    esp_err_t result=complete ? transfer(request,s,info) :
        httpd_resp_send_err(request,HTTPD_404_NOT_FOUND,"Recording not found");
    free(s);
    return result;
}

esp_err_t platform_phone_recording_info(httpd_req_t *r) { return phone_recording(r,true); }
esp_err_t platform_phone_recording_audio(httpd_req_t *r) { return phone_recording(r,false); }

static esp_err_t share_subtitles(httpd_req_t *request)
{
    platform_recorder_t *s = request->user_ctx;
    if (!authorize(request, s)) {
        return ESP_OK;
    }
    char hash[65];
    if (!s->share_hash[0]
        || httpd_req_get_hdr_value_str(request, "X-Mosaico-SHA256", hash, sizeof(hash)) != ESP_OK
        || strcmp(hash, s->share_hash)) {
        httpd_resp_set_status(request, "409 Conflict");
        return httpd_resp_sendstr(request, "Recording mismatch");
    }
    unsigned bytes = request->content_len;
    size_t total, used;
    if (!bytes || bytes > RECORDER_SUBTITLE_BYTES) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Subtitle size");
    }
    if (esp_littlefs_info("app_store", &total, &used) != ESP_OK || used > total
        || total - used < RESERVE_BYTES + bytes) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Storage full");
    }
    uint8_t *data = malloc(bytes);
    if (!data) {
        return ESP_FAIL;
    }
    unsigned received = 0;
    int64_t deadline = esp_timer_get_time() + 8000000;
    while (received < bytes && !atomic_load(&s->share_stopping) && esp_timer_get_time() < deadline) {
        int count = httpd_req_recv(request, (char *)data + received, bytes - received);
        if (count <= 0) {
            break;
        }
        received += (unsigned)count;
    }
    esp_err_t result = ESP_FAIL;
    if (received != bytes || atomic_load(&s->share_stopping)) {
        goto done;
    }
    if (!recorder_subtitles_validate(data, bytes, s->share_duration)) {
        result = httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid subtitles");
        goto done;
    }
    char path[sizeof(s->path)], staging[sizeof(s->staging)];
    recording_path(path, sizeof(path), s->stem, "sub");
    recording_path(staging, sizeof(staging), s->stem, "spt");
    FILE *file = fopen(staging, "wb");
    if (file) {
        bool complete = fwrite(data, 1, bytes, file) == bytes
                        && fflush(file) == 0 && fsync(fileno(file)) == 0;
        if (fclose(file) == 0 && complete && !atomic_load(&s->share_stopping)
            && rename(staging, path) == 0) {
            result = httpd_resp_sendstr(request, "Saved");
        } else {
            (void)unlink(staging);
        }
    }
done:
    free(data);
    return result;
}

static int unshare(void *context)
{
    app_platform_t *p = context;
    platform_recorder_t *s = p->recorder;
    if (!s || !s->sharing) {
        return MOSAICO_OK;
    }
    atomic_store(&s->share_stopping, true);
    int result = platform_network_close(p);
    if (result == MOSAICO_OK) {
        s->sharing = false;
    }
    return result;
}

static int share(void *context, uint32_t id, uint32_t *code)
{
    app_platform_t *p = context;
    platform_recorder_t *s = get_session(p);
    if (!s || !code || s->kind != SESSION_NONE || s->sharing || p->server || p->wifi_started) {
        return MOSAICO_ERROR;
    }
    uint32_t index = recording_index(s, id);
    if (index == s->count) {
        return MOSAICO_ERROR;
    }
    const char *password=app_connectivity_ap_password(p->connectivity);
    if (!password) return MOSAICO_ERROR;
    s->sharing = true;
    if (platform_open_ap(p, MOSAICO_HOTSPOT_SSID, password,
                         MOSAICO_HOTSPOT_CHANNEL) != MOSAICO_OK) {
        (void)unshare(p);
        return MOSAICO_ERROR;
    }
    s->code_failures = 0;
    *code = esp_random() % 900000u + 100000u;
    snprintf(s->share_code, sizeof(s->share_code), "%06lu", (unsigned long)*code);
    const recording_entry_t *entry = &s->entries[index];
    strcpy(s->stem, entry->stem);
    recording_path(s->path, sizeof(s->path), s->stem, "wav");
    s->share_bytes = entry->info.bytes;
    s->share_duration = entry->info.duration_ms;
    s->share_hash[0] = 0;
    p->http_config = (httpd_config_t)HTTPD_DEFAULT_CONFIG();
    p->http_config.server_port = 8080;
    p->http_config.stack_size = 8192;
    p->http_config.recv_wait_timeout = 2;
    p->http_config.send_wait_timeout = 2;
    p->http_config.max_open_sockets = 3;
    p->http_config.open_fn = platform_ap_http_open;
    atomic_store(&s->share_stopping, false);
    esp_err_t error = httpd_start(&p->server, &p->http_config);
    const httpd_uri_t info = {.uri="/recording/info",.method=HTTP_GET,.handler=share_info,.user_ctx=s};
    const httpd_uri_t audio = {.uri="/recording/audio",.method=HTTP_GET,.handler=share_audio,.user_ctx=s};
    if (error == ESP_OK) {
        error = httpd_register_uri_handler(p->server, &info);
    }
    if (error == ESP_OK) {
        error = httpd_register_uri_handler(p->server, &audio);
    }
    if (error == ESP_OK) {
        const httpd_uri_t subtitles = {
            .uri="/recording/subtitles",.method=HTTP_POST,.handler=share_subtitles,.user_ctx=s
        };
        error = httpd_register_uri_handler(p->server, &subtitles);
    }
    if (error != ESP_OK) {
        (void)unshare(p);
        return MOSAICO_ERROR;
    }
    return MOSAICO_OK;
}

void platform_recorder_services(app_platform_t *p)
{
    p->recorder_service = (mosaico_recorder_v1){
        .abi=MOSAICO_RECORDER_ABI,.size=sizeof(p->recorder_service),.context=p,
        .status=status,.record=record,.pause=pause_recording,.stop=stop,.entry=entry,.play=play,.progress=progress,.share=share,.unshare=unshare,.caption=caption,
        .timestamp_name=timestamp_name,.remove=remove_recording,.recording_limit_ms=recording_limit_ms
    };
}

int platform_recorder_close(app_platform_t *p)
{
    platform_recorder_t *s = p->recorder;
    if (!s) {
        return MOSAICO_OK;
    }
    if (unshare(p) != MOSAICO_OK) {
        return MOSAICO_BUSY;
    }
    request_stop(s);
    reap(s);
    if (s->kind != SESSION_NONE) {
        return MOSAICO_BUSY;
    }
    free(s->subtitles);
    free(s);
    p->recorder = NULL;
    return MOSAICO_OK;
}
