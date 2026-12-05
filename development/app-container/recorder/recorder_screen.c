#include "recorder_screen.h"
#include "mosaico_app_v2.h"
#include "recorder_ui_ids.h"

enum { AUTO_BLANK_MS = 60000 };

static int set_blank(recorder_screen_t *screen, const mosaico_ui_v1 *ui, bool blank)
{
    int result = ui->visible(ui->context, GSP_RECORDER_BIND_BLANK_COVER, blank);
    if (result == MOSAICO_OK) {
        screen->blank = blank;
    }
    return result;
}

bool recorder_screen_event(recorder_screen_t *screen, const mosaico_ui_v1 *ui,
                           uint16_t action, bool recording)
{
    if (action == GSP_RECORDER_ACT_ID_WAKE) {
        if (screen->blank) {
            (void)set_blank(screen, ui, false);
        }
        return true;
    }
    if (screen->blank) {
        return true;
    }
    if (action == GSP_RECORDER_ACT_ID_BLANK) {
        if (recording) {
            (void)set_blank(screen, ui, true);
        }
        return true;
    }
    return false;
}

int recorder_screen_refresh(recorder_screen_t *screen, const mosaico_ui_v1 *ui,
                            bool recording, uint32_t elapsed_ms)
{
    if (screen->blank && !recording) {
        return set_blank(screen, ui, false);
    }
    if (!recording || screen->auto_blank_done || elapsed_ms < AUTO_BLANK_MS) {
        return MOSAICO_OK;
    }
    int result = screen->blank ? MOSAICO_OK : set_blank(screen, ui, true);
    if (result == MOSAICO_OK) {
        screen->auto_blank_done = true;
    }
    return result;
}
