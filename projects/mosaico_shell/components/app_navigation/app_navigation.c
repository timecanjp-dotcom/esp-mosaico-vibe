#include "app_navigation.h"
#include <stdlib.h>

enum { SCREEN_EDGE=480, BOTTOM_EDGE=448, MIN_TRAVEL=80, MAX_DRIFT=64, MAX_DURATION_MS=1200 };

bool app_navigation_touch(app_navigation_t *nav, app_touch_phase_t phase,
                          int x, int y, unsigned contacts, uint64_t time_ms)
{
    if (!nav) return false;
    if (phase==APP_TOUCH_CANCEL || contacts>1 || x<0 || x>=SCREEN_EDGE || y<0 || y>=SCREEN_EDGE) {
        nav->tracking=false;
        return false;
    }
    if (phase==APP_TOUCH_DOWN) {
        nav->tracking=contacts==1 && y>=BOTTOM_EDGE;
        nav->start_x=x; nav->start_y=y; nav->start_ms=time_ms;
        return false;
    }
    if (!nav->tracking) return false;
    if (time_ms<nav->start_ms || time_ms-nav->start_ms>MAX_DURATION_MS
            || abs(x-nav->start_x)>MAX_DRIFT) {
        nav->tracking=false;
        return false;
    }
    if (phase!=APP_TOUCH_UP) return false;
    nav->tracking=false;
    return nav->start_y-y>=MIN_TRAVEL;
}
