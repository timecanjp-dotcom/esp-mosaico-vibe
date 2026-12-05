#pragma once
#include "mosaico_app_v2.h"
#include "mosaico_audio_v1.h"
#include "mosaico_ui_v1.h"
#include "mosaico_radio_v1.h"
#include <stdbool.h>
typedef struct {
    const mosaico_audio_v1 *audio;
    const mosaico_ui_v1 *ui;
    const mosaico_radio_v1 *radio;
    mosaico_radio_catalog catalog;
    uint32_t state,volume,painted_state,painted_volume,last_bytes;
    uint32_t station,painted_station;
    uint64_t progress_us;
    bool active,closing,failed,painted,restart;
    bool start_failed,painted_start_failed;
    bool manage_requested,managing,manage_close,manage_failed,load_failed;
    char password[MOSAICO_RADIO_PASSWORD_BYTES],volume_text[sizeof("音量 100%")],name_text[MOSAICO_RADIO_NAME_BYTES];
} app_radio_t;
int app_radio_start(app_radio_t *,const mosaico_audio_v1 *,const mosaico_ui_v1 *,const mosaico_radio_v1 *);
int app_radio_poll(app_radio_t *,uint64_t now_us);
int app_radio_stop(app_radio_t *);
