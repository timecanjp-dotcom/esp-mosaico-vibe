#include "app_navigation.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    app_navigation_t n={0};
    assert(!app_navigation_touch(&n,APP_TOUCH_DOWN,240,470,1,100));
    assert(!app_navigation_touch(&n,APP_TOUCH_MOVE,240,400,1,200));
    assert(app_navigation_touch(&n,APP_TOUCH_UP,240,360,0,300));
    assert(!app_navigation_touch(&n,APP_TOUCH_UP,240,350,0,310));
    /* Ordinary viewfinder motion and short taps must not exit. */
    app_navigation_touch(&n,APP_TOUCH_DOWN,240,300,1,400);
    assert(!app_navigation_touch(&n,APP_TOUCH_UP,240,100,0,500));
    app_navigation_touch(&n,APP_TOUCH_DOWN,240,470,1,600);
    assert(!app_navigation_touch(&n,APP_TOUCH_UP,240,450,0,700));
    /* Multi-touch, cancelled input and horizontal detours invalidate intent. */
    app_navigation_touch(&n,APP_TOUCH_DOWN,240,470,1,800);
    app_navigation_touch(&n,APP_TOUCH_MOVE,240,450,2,850);
    assert(!app_navigation_touch(&n,APP_TOUCH_UP,240,350,0,900));
    app_navigation_touch(&n,APP_TOUCH_DOWN,240,470,1,1000);
    app_navigation_touch(&n,APP_TOUCH_CANCEL,240,460,0,1010);
    assert(!app_navigation_touch(&n,APP_TOUCH_UP,240,350,0,1100));
    app_navigation_touch(&n,APP_TOUCH_DOWN,240,470,1,1200);
    app_navigation_touch(&n,APP_TOUCH_MOVE,320,440,1,1250);
    assert(!app_navigation_touch(&n,APP_TOUCH_UP,240,350,0,1300));
    /* Long holds and backwards timestamps cannot cause a late exit. */
    app_navigation_touch(&n,APP_TOUCH_DOWN,240,470,1,1400);
    assert(!app_navigation_touch(&n,APP_TOUCH_UP,240,350,0,2700));
    app_navigation_touch(&n,APP_TOUCH_DOWN,240,470,1,2800);
    assert(!app_navigation_touch(&n,APP_TOUCH_UP,240,350,0,2799));
    /* Exact edge threshold, then another independent gesture. */
    app_navigation_touch(&n,APP_TOUCH_DOWN,240,448,1,3000);
    assert(app_navigation_touch(&n,APP_TOUCH_UP,240,368,0,3200));
    app_navigation_touch(&n,APP_TOUCH_DOWN,240,470,1,3300);
    assert(app_navigation_touch(&n,APP_TOUCH_UP,240,360,0,3500));
    puts("Navigation: edge swipe, one-shot, taps, viewfinder motion, multitouch, drift and timeout passed");
    return 0;
}
