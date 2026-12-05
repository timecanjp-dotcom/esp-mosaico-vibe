#include "app_hourglass.h"
#include "hourglass_ui_ids.h"
#include "mosaico_app_v2.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static app_hourglass_t hourglass;
static uint64_t now;
static int event = -1;
static mosaico_acceleration pose = {.z_g = 1};
static unsigned visible[1024];
static const uint32_t flight_keys[] = HOURGLASS_FLIGHT_KEYS;
static const uint16_t flight_binds[] = HOURGLASS_FLIGHT_BINDS;
static const int16_t cell_y[] = HOURGLASS_CELL_Y;
static int32_t flight_y[HOURGLASS_FLIGHTS+HOURGLASS_DROPS];
static const uint16_t clock_ids[4][10] = HOURGLASS_CLOCK_DIGITS;
static const uint8_t first_col[] = HOURGLASS_FIRST_COL;
static const uint8_t last_col[] = HOURGLASS_LAST_COL;
static char hint[48], time_status[48];

static int sample(void *ctx, mosaico_acceleration *out)
{
    (void)ctx;
    *out = pose;
    return MOSAICO_OK;
}
static int action(void *ctx, uint16_t *out)
{
    (void)ctx;
    if (event < 0) return MOSAICO_BUSY;
    *out = event;
    event = -1;
    return MOSAICO_OK;
}
static int set_visible(void *ctx, uint16_t bind, uint32_t value)
{
    (void)ctx;
    assert(bind < sizeof(visible) / sizeof(visible[0]) && value <= 1);
    visible[bind] = value;
    return MOSAICO_OK;
}
static int set_text(void *ctx, uint16_t bind, const char *text)
{
    (void)ctx;
    if (bind == GSP_HOURGLASS_BIND_SETUP_HINT) strcpy(hint, text);
    if (bind == GSP_HOURGLASS_BIND_TIME_STATUS) strcpy(time_status, text);
    return MOSAICO_OK;
}
static int set_position(void *ctx, uint32_t component, int32_t x, int32_t y)
{
    (void)ctx;
    for (unsigned i = 0; i < HOURGLASS_FLIGHTS+HOURGLASS_DROPS; ++i) {
        if (component != flight_keys[i]) continue;
        assert(x >= 15 && x < 285 && y >= 101 && y < 425);
        flight_y[i] = y;
        return MOSAICO_OK;
    }
    assert(false);
    return MOSAICO_ERROR;
}
static const mosaico_ui_v1 ui = {.text = set_text, .visible = set_visible, .next_event = action, .position = set_position};
static const mosaico_platform_v1 platform = {.ui = &ui, .acceleration = sample};

static void tick(unsigned count, bool fresh)
{
    for (unsigned i = 0; i < count; ++i) {
        now += 50000;
        if (fresh) pose.sample_ms = now / 1000;
        assert(app_hourglass_poll(&hourglass, now) == MOSAICO_OK);
        unsigned total = 0;
        for (unsigned row = 0; row < HOURGLASS_ROWS; ++row)
            for (unsigned col = 0; col < HOURGLASS_WIDTH; ++col) {
                unsigned index = row * HOURGLASS_WIDTH + col;
                if (hourglass.grains[index]) {
                    assert(col >= first_col[row] && col <= last_col[row]);
                    ++total;
                }
            }
        assert(total == HOURGLASS_GRAINS);
    }
}
static void press(unsigned id)
{
    event = id;
    tick(1, true);
}
static unsigned lower_grains(void)
{
    unsigned n = 0;
    for (unsigned i = (HOURGLASS_ROWS/2 + 1)*HOURGLASS_WIDTH; i < HOURGLASS_ROWS*HOURGLASS_WIDTH; ++i)
        n += hourglass.grains[i];
    return n;
}
static unsigned grain_column_sum(void)
{
    unsigned sum = 0;
    for (unsigned i = 0; i < HOURGLASS_ROWS*HOURGLASS_WIDTH; ++i)
        if (hourglass.grains[i]) sum += i % HOURGLASS_WIDTH;
    return sum;
}

static void check_horizontal_flow(void)
{
    static const mosaico_acceleration right[] = {
        {.x_g = 1, .rotation = 0}, {.y_g = -1, .rotation = 90},
        {.x_g = -1, .rotation = 180}, {.y_g = 1, .rotation = 270},
    };
    for (unsigned i = 0; i < sizeof(right)/sizeof(right[0]); ++i) {
        app_hourglass_init(&hourglass, &platform);
        unsigned initial = grain_column_sum();
        pose = right[i];
        tick(30, true);
        assert(grain_column_sum() > initial);

        app_hourglass_init(&hourglass, &platform);
        pose.x_g = -pose.x_g;
        pose.y_g = -pose.y_g;
        tick(30, true);
        assert(grain_column_sum() < initial);
    }
}

static void arm_from_free(unsigned seconds)
{
    press(GSP_HOURGLASS_ACT_ID_SETTINGS);
    assert(hourglass.mode == HOURGLASS_SETUP);
    while (hourglass.preset >= 60) press(GSP_HOURGLASS_ACT_ID_MINUTES_MINUS);
    while (hourglass.preset > seconds) press(GSP_HOURGLASS_ACT_ID_SECONDS_MINUS);
    if (!hourglass.preset) {
        press(GSP_HOURGLASS_ACT_ID_ARM);
        assert(hourglass.mode == HOURGLASS_SETUP && !strcmp(hint,"请设置至少1秒"));
    }
    while (hourglass.preset < seconds) press(GSP_HOURGLASS_ACT_ID_SECONDS_PLUS);
    press(GSP_HOURGLASS_ACT_ID_ARM);
    assert(hourglass.mode == HOURGLASS_ARMED && visible[GSP_HOURGLASS_BIND_CLOCK]);
}
int main(void)
{
    // Cross the low 32-bit microsecond boundary during the first interpolated move.
    now = UINT32_MAX - 1075000u;
    app_hourglass_init(&hourglass, &platform);
    tick(20, true);
    assert(hourglass.mode == HOURGLASS_FREE && lower_grains() == 0);
    pose = (mosaico_acceleration){.y_g = -1};
    tick(1, true);
    assert(hourglass.flights[0].active && visible[flight_binds[0]]);
    unsigned from=hourglass.flights[0].path[0];
    unsigned to=hourglass.flights[0].path[hourglass.flights[0].steps];
    assert(flight_y[0] == cell_y[from]);
    tick(1, false);
    assert(flight_y[0] > cell_y[from] && flight_y[0] < cell_y[to]);
    tick(800, true);
    if (lower_grains()!=HOURGLASS_GRAINS)
        fprintf(stderr,"Upright grains in lower chamber: %u/%u\n",lower_grains(),HOURGLASS_GRAINS);
    assert(lower_grains()==HOURGLASS_GRAINS);
    pose = (mosaico_acceleration){.y_g = 1, .rotation = 180};
    tick(1, true);
    assert(lower_grains() < HOURGLASS_GRAINS / 2);

    pose = (mosaico_acceleration){.z_g = 1};
    press(GSP_HOURGLASS_ACT_ID_SETTINGS);
    for (int i = 0; i < 3; ++i) press(GSP_HOURGLASS_ACT_ID_MINUTES_MINUS);
    press(GSP_HOURGLASS_ACT_ID_ARM);
    assert(hourglass.mode == HOURGLASS_SETUP && !strcmp(hint,"请设置至少1秒"));
    for (int i = 0; i < 3; ++i) press(GSP_HOURGLASS_ACT_ID_SECONDS_PLUS);
    press(GSP_HOURGLASS_ACT_ID_ARM);
    tick(60, true);
    assert(hourglass.mode == HOURGLASS_ARMED && lower_grains() == 0 && visible[clock_ids[3][3]]);
    assert(!strcmp(time_status,"竖放静置"));
    pose = (mosaico_acceleration){.y_g = -1};
    tick(3, true);
    tick(30, false);
    assert(hourglass.mode == HOURGLASS_ARMED);
    tick(20, true);
    assert(hourglass.mode == HOURGLASS_RUNNING && !strcmp(time_status,"倒计时中"));
    unsigned stream_moves = 0;
    for (unsigned i = 0; i < 25; ++i) {
        unsigned slot=HOURGLASS_FLIGHTS+(i%HOURGLASS_DROPS);
        int32_t before=flight_y[slot];
        tick(1, true);
        if (flight_y[slot]!=before) ++stream_moves;
    }
    assert(stream_moves > 5);
    assert(lower_grains() > HOURGLASS_GRAINS / 4 && lower_grains() < HOURGLASS_GRAINS / 2);
    // The monotonic timer keeps running after a gentle pickup.
    pose = (mosaico_acceleration){.y_g = -0.7071f, .z_g = 0.7071f};
    tick(60, true);
    assert(hourglass.mode == HOURGLASS_DONE && lower_grains() == HOURGLASS_GRAINS);
    unsigned bottom = HOURGLASS_ROWS - 1;
    assert(hourglass.grains[bottom*HOURGLASS_WIDTH + first_col[bottom]]);
    assert(hourglass.grains[bottom*HOURGLASS_WIDTH + last_col[bottom]]);
    for (int i = 0; i < 4; ++i) assert(visible[clock_ids[i][0]]);
    for (unsigned i=0;i<HOURGLASS_FLIGHTS+HOURGLASS_DROPS;++i) assert(!visible[flight_binds[i]]);
    assert(visible[GSP_HOURGLASS_BIND_DONE] && !strcmp(time_status,"时间到"));

    press(GSP_HOURGLASS_ACT_ID_SETTINGS_DONE);
    press(GSP_HOURGLASS_ACT_ID_CANCEL);
    arm_from_free(3);
    pose = (mosaico_acceleration){.y_g = -1};
    tick(20, true);
    assert(hourglass.mode == HOURGLASS_RUNNING);
    pose.x_g = 1.6f;
    tick(1, true);
    pose.x_g = 0;
    tick(3, true);
    assert(hourglass.mode == HOURGLASS_RUNNING);
    pose.x_g = -1.6f;
    tick(1, true);
    assert(hourglass.mode == HOURGLASS_FREE && !hourglass.end_at);
    assert(!visible[GSP_HOURGLASS_BIND_CLOCK] && visible[GSP_HOURGLASS_BIND_FREE_PANEL]);
    check_horizontal_flow();
    puts("Intermediate positions and falling stream, left/right at all locked angles, free flow and flip, stable upright start, actual elapsed countdown, zero, single bump, and shake reset passed.");
}
