#include "app_recorder.h"
#include "mosaico_app_v2.h"
#include "recorder_screen.h"
#include "recorder_ui_ids.h"

enum { PAGE_HOME, PAGE_RECORD, PAGE_LIST, PAGE_PLAY, PAGE_SHARE, PAGE_DELETE, PAGE_COUNT };
static const uint16_t panels[PAGE_COUNT] = {
    GSP_RECORDER_BIND_HOME_PANEL, GSP_RECORDER_BIND_RECORD_PANEL,
    GSP_RECORDER_BIND_LIST_PANEL, GSP_RECORDER_BIND_PLAY_PANEL, GSP_RECORDER_BIND_SHARE_PANEL,
    GSP_RECORDER_BIND_DELETE_PANEL
};

static void text(app_recorder_t *app, uint16_t bind, const char *value)
{
    (void)app->ui->text(app->ui->context, bind, value);
}

static void format_time(uint32_t milliseconds, char value[6])
{
    uint32_t seconds = milliseconds / 1000u;
    uint32_t minutes = seconds / 60u;
    seconds %= 60u;
    value[0] = '0' + (char)(minutes / 10u % 10u);
    value[1] = '0' + (char)(minutes % 10u);
    value[2] = ':';
    value[3] = '0' + (char)(seconds / 10u);
    value[4] = '0' + (char)(seconds % 10u);
    value[5] = 0;
}

static bool recording_limit(const mosaico_recorder_v1 *audio, uint32_t *limit)
{
    return audio->size >= offsetof(mosaico_recorder_v1, recording_limit_ms) + sizeof(audio->recording_limit_ms)
           && audio->recording_limit_ms && audio->recording_limit_ms(audio->context, limit) == MOSAICO_OK;
}

static void show_remaining(app_recorder_t *app, uint16_t bind, uint32_t milliseconds)
{
    static const char label[] = "剩余可录 ";
    char remaining[sizeof(label) - 1 + 6];
    for (unsigned i = 0; i < sizeof(label) - 1; ++i) {
        remaining[i] = label[i];
    }
    format_time(milliseconds, remaining + sizeof(label) - 1);
    text(app, bind, remaining);
}

static bool can_delete(const mosaico_recorder_v1 *audio)
{
    return audio->size >= offsetof(mosaico_recorder_v1, remove) + sizeof(audio->remove) && audio->remove;
}

static void recording_title(app_recorder_t *app, uint16_t bind)
{
    char title[32];
    const mosaico_recorder_v1 *audio = app->audio;
    if (audio->size < offsetof(mosaico_recorder_v1, timestamp_name) + sizeof(audio->timestamp_name)
        || !audio->timestamp_name
        || audio->timestamp_name(audio->context, app->index, title, sizeof(title)) != MOSAICO_OK) {
        static const char prefix[] = "录音 ";
        for (unsigned i = 0; i < sizeof(prefix) - 1; ++i) {
            title[i] = prefix[i];
        }
        unsigned position = app->index + 1;
        title[7] = '0' + (char)(position / 10);
        title[8] = '0' + (char)(position % 10);
        title[9] = 0;
    }
    text(app, bind, title);
}

static void catalog(app_recorder_t *app)
{
    mosaico_recording recording;
    bool found = app->audio->entry(app->audio->context, app->index, &recording) == MOSAICO_OK;
    app->page_dirty |= app->list_has_recording != found;
    app->list_has_recording = found;
    if (!found) {
        text(app, GSP_RECORDER_BIND_FILE_NAME, "没有录音");
        text(app, GSP_RECORDER_BIND_FILE_TIME, "");
        return;
    }
    char duration[6];
    format_time(recording.duration_ms, duration);
    recording_title(app, GSP_RECORDER_BIND_FILE_NAME);
    text(app, GSP_RECORDER_BIND_FILE_TIME, duration);
}

static void enter(app_recorder_t *app, unsigned page)
{
    app->page = page;
    app->page_dirty = true;
    app->last_state = UINT32_MAX;
    app->last_second = UINT32_MAX;
    app->last_percent = UINT32_MAX;
    if (page == PAGE_LIST) {
        catalog(app);
    } else if (page == PAGE_HOME) {
        uint32_t limit_ms = 0;
        if (recording_limit(app->audio, &limit_ms)) {
            show_remaining(app, GSP_RECORDER_BIND_HOME_REMAINING, limit_ms);
        } else {
            text(app, GSP_RECORDER_BIND_HOME_REMAINING, "");
        }
    }
}

static void prompt_delete(app_recorder_t *app)
{
    mosaico_recording selected;
    const mosaico_recorder_v1 *audio = app->audio;
    if (!can_delete(audio) || audio->entry(audio->context, app->index, &selected) != MOSAICO_OK) {
        return;
    }
    app->delete_target = selected.id;
    app->delete_return_page = app->page;
    app->stopping = false;
    recording_title(app, GSP_RECORDER_BIND_DELETE_NAME);
    text(app, GSP_RECORDER_BIND_DELETE_NOTICE, "删除后无法恢复");
    enter(app, PAGE_DELETE);
}

static void show_page(app_recorder_t *app)
{
    if (!app->page_dirty) {
        return;
    }
    bool ready = true;
    for (unsigned i = 0; i < PAGE_COUNT; ++i) {
        if (app->ui->visible(app->ui->context, panels[i], app->page == i && !app->screen.blank) != MOSAICO_OK) {
            ready = false;
        }
    }
    if (app->page == PAGE_LIST || app->page == PAGE_PLAY) {
        bool list = app->page == PAGE_LIST;
        uint16_t bind = list ? GSP_RECORDER_BIND_LIST_DELETE_BUTTON : GSP_RECORDER_BIND_DELETE_BUTTON;
        bool visible = can_delete(app->audio) && (!list || app->list_has_recording);
        if (app->ui->visible(app->ui->context, bind, visible) != MOSAICO_OK) {
            ready = false;
        }
    }
    app->page_dirty = !ready;
}

static void event(app_recorder_t *app, uint16_t action, const mosaico_recorder_status *status)
{
    const mosaico_recorder_v1 *audio = app->audio;
    bool recording = status->state == MOSAICO_RECORDER_RECORDING;
    if (recorder_screen_event(&app->screen, app->ui, action, recording && app->page == PAGE_RECORD)) {
        return;
    }
    if (action == GSP_RECORDER_ACT_ID_DELETE_PROMPT &&
        (app->page == PAGE_LIST || (app->page == PAGE_PLAY && !app->stopping))) {
        prompt_delete(app);
        return;
    }
    if (app->page == PAGE_HOME) {
        if (action == GSP_RECORDER_ACT_ID_START_RECORDING) {
            if (audio->record(audio->context) == MOSAICO_OK) {
                app->screen.auto_blank_done = false;
                uint32_t limit_ms = 0;
                app->record_limit_ms = recording_limit(audio, &limit_ms) ? limit_ms : 0;
                text(app, GSP_RECORDER_BIND_REMAINING, "");
                app->stopping = false;
                enter(app, PAGE_RECORD);
            } else {
                text(app, GSP_RECORDER_BIND_NOTICE, "录音启动失败");
            }
        } else if (action == GSP_RECORDER_ACT_ID_OPEN_LIST) {
            app->index = 0;
            enter(app, PAGE_LIST);
        }
    } else if (app->page == PAGE_RECORD && !app->stopping) {
        if (action == GSP_RECORDER_ACT_ID_STOP) {
            app->stopping = audio->stop(audio->context) == MOSAICO_OK;
        } else if (action == GSP_RECORDER_ACT_ID_PAUSE &&
                   (recording || status->state == MOSAICO_RECORDER_PAUSED)) {
            (void)audio->pause(audio->context, recording);
        }
    } else if (app->page == PAGE_LIST) {
        if (action == GSP_RECORDER_ACT_ID_RETURN_TO_HOME) {
            enter(app, PAGE_HOME);
        } else if (action == GSP_RECORDER_ACT_ID_OLDER && app->index + 1 < status->recordings) {
            ++app->index;
            catalog(app);
        } else if (action == GSP_RECORDER_ACT_ID_NEWER && app->index > 0) {
            --app->index;
            catalog(app);
        } else if (action == GSP_RECORDER_ACT_ID_SHARE_FILE) {
            mosaico_recording selected;
            uint32_t code;
            if (audio->entry(audio->context, app->index, &selected) == MOSAICO_OK &&
                audio->share(audio->context, selected.id, &code) == MOSAICO_OK) {
                char digits[7];
                digits[6] = 0;
                for (unsigned i = 6; i > 0; --i) {
                    digits[i - 1] = '0' + (char)(code % 10u);
                    code /= 10u;
                }
                text(app, GSP_RECORDER_BIND_SHARE_CODE, digits);
                app->stopping = false;
                enter(app, PAGE_SHARE);
            }
        } else if (action == GSP_RECORDER_ACT_ID_PLAY_FILE) {
            mosaico_recording selected;
            if (audio->entry(audio->context, app->index, &selected) == MOSAICO_OK &&
                audio->play(audio->context, selected.id) == MOSAICO_OK) {
                app->duration_ms = selected.duration_ms;
                app->stopping = false;
                enter(app, PAGE_PLAY);
            }
        }
    } else if (app->page == PAGE_SHARE && action == GSP_RECORDER_ACT_ID_STOP_SHARE) {
        app->stopping = true;
    } else if (app->page == PAGE_PLAY && !app->stopping && action == GSP_RECORDER_ACT_ID_STOP_PLAYBACK) {
        if (status->state == MOSAICO_RECORDER_PLAYING) {
            app->stopping = audio->stop(audio->context) == MOSAICO_OK;
        } else {
            enter(app, PAGE_LIST);
        }
    } else if (app->page == PAGE_DELETE && !app->stopping) {
        if (action == GSP_RECORDER_ACT_ID_DELETE_CANCEL) {
            enter(app, app->delete_return_page);
        } else if (action == GSP_RECORDER_ACT_ID_DELETE_CONFIRM) {
            app->stopping = status->state != MOSAICO_RECORDER_PLAYING || audio->stop(audio->context) == MOSAICO_OK;
            text(app, GSP_RECORDER_BIND_DELETE_NOTICE, app->stopping ? "正在删除" : "删除失败，请重试");
        }
    }
}

static void update(app_recorder_t *app, const mosaico_recorder_status *status)
{
    bool recording = status->state == MOSAICO_RECORDER_RECORDING;
    (void)recorder_screen_refresh(&app->screen, app->ui,
                                  recording && app->page == PAGE_RECORD, status->position_ms);
    if (app->screen.blank) {
        return;
    }
    if (app->page == PAGE_RECORD &&
        (status->state == MOSAICO_RECORDER_FINISHED || status->state == MOSAICO_RECORDER_ERROR)) {
        enter(app, PAGE_HOME);
        text(app, GSP_RECORDER_BIND_NOTICE,
             status->state == MOSAICO_RECORDER_FINISHED ? "录音已保存" : "录音保存失败");
        return;
    }
    if (app->page == PAGE_PLAY &&
        (status->state == MOSAICO_RECORDER_ERROR ||
         (app->stopping && status->state == MOSAICO_RECORDER_FINISHED))) {
        enter(app, PAGE_LIST);
        if (status->state == MOSAICO_RECORDER_ERROR) {
            text(app, GSP_RECORDER_BIND_FILE_TIME, "");
        }
        return;
    }
    if (app->page == PAGE_SHARE && app->stopping &&
        app->audio->unshare(app->audio->context) == MOSAICO_OK) {
        enter(app, PAGE_LIST);
    }
    if (app->page == PAGE_DELETE && app->stopping && status->state != MOSAICO_RECORDER_PLAYING) {
        int result = app->audio->remove(app->audio->context, app->delete_target);
        if (result != MOSAICO_BUSY) {
            app->stopping = false;
            if (result == MOSAICO_OK) {
                if (app->index > 0 && app->index + 1 >= status->recordings) {
                    --app->index;
                }
                enter(app, PAGE_LIST);
            } else {
                text(app, GSP_RECORDER_BIND_DELETE_NOTICE, "删除失败，请重试");
            }
        }
        return;
    }
    if (app->page != PAGE_RECORD && app->page != PAGE_PLAY) {
        return;
    }
    if (app->last_second != status->position_ms / 1000u) {
        char elapsed[6];
        format_time(status->position_ms, elapsed);
        text(app, app->page == PAGE_RECORD ? GSP_RECORDER_BIND_ELAPSED : GSP_RECORDER_BIND_POSITION, elapsed);
        if (app->page == PAGE_RECORD && app->record_limit_ms != 0) {
            uint32_t elapsed_ms = status->position_ms / 1000u * 1000u;
            uint32_t remaining_ms = elapsed_ms < app->record_limit_ms ? app->record_limit_ms - elapsed_ms : 0;
            show_remaining(app, GSP_RECORDER_BIND_REMAINING, remaining_ms);
        }
        app->last_second = status->position_ms / 1000u;
    }
    if (app->page == PAGE_RECORD && status->state != app->last_state) {
        bool paused = status->state == MOSAICO_RECORDER_PAUSED;
        text(app, GSP_RECORDER_BIND_STATUS, paused ? "已暂停" : "录音中");
        text(app, GSP_RECORDER_BIND_PAUSE_LABEL, paused ? "继续" : "暂停");
    } else if (app->page == PAGE_PLAY) {
        uint32_t duration_ms = app->duration_ms;
        uint32_t position_ms = status->position_ms < duration_ms ? status->position_ms : duration_ms;
        uint32_t percent = duration_ms ? position_ms * 100u / duration_ms : 0;
        if (app->last_percent != percent
            && app->audio->progress(app->audio->context, GSP_RECORDER_BIND_PROGRESS, percent) == MOSAICO_OK) {
            app->last_percent = percent;
        }
        if (app->last_state == UINT32_MAX) {
            char duration[6];
            format_time(app->duration_ms, duration);
            text(app, GSP_RECORDER_BIND_DURATION, duration);
        }
    }
    app->last_state = status->state;
}

int app_recorder_start(app_recorder_t *app, const mosaico_recorder_v1 *audio, const mosaico_ui_v1 *ui)
{
    app->audio = audio;
    app->ui = ui;
    app->screen = (recorder_screen_t){0};
    enter(app, PAGE_HOME);
    return MOSAICO_OK;
}

int app_recorder_poll(app_recorder_t *app)
{
    mosaico_recorder_status status;
    if (app->audio->status(app->audio->context, &status) != MOSAICO_OK) {
        return MOSAICO_ERROR;
    }
    bool was_blank = app->screen.blank;
    update(app, &status);
    uint16_t action;
    if (app->ui->next_event(app->ui->context, &action) == MOSAICO_OK) {
        event(app, action, &status);
    }
    if (was_blank != app->screen.blank) {
        app->page_dirty = true;
    }
    show_page(app);
    return MOSAICO_OK;
}
