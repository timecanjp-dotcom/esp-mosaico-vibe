#include "app_hourglass.h"
#include "hourglass_ui_ids.h"
#include "mosaico_app_v2.h"

enum {
    FRAME_US = 20000, UPRIGHT_US = 750000, SECOND_US = 1000000, MAX_MINUTES = 59,
    WIDTH = HOURGLASS_WIDTH, ROWS = HOURGLASS_ROWS,
    CELLS = WIDTH * ROWS, GRAINS = HOURGLASS_GRAINS, NECK = ROWS / 2,
    SAND_DRAWS = 28, SAND_MOVES = 4, FLIGHTS = HOURGLASS_FLIGHTS, DROPS = HOURGLASS_DROPS,
    PATH_STEPS = HOURGLASS_PATH_STEPS, NECK_CELL = NECK * WIDTH + WIDTH/2,
    FLIGHT_BASE_MS = 84, FLIGHT_STEP_MS = 20, MAX_ADJACENT_X = 21,
};
_Static_assert(CELLS <= (int)HOURGLASS_CELL_CAPACITY, "Increase the context cell capacity");

static const uint8_t first_col[] = HOURGLASS_FIRST_COL;
static const uint8_t last_col[] = HOURGLASS_LAST_COL;
static const uint16_t upper[] = HOURGLASS_UPPER;
static const uint16_t lower[] = HOURGLASS_LOWER;
_Static_assert(FLIGHTS+DROPS <= (int)HOURGLASS_FLIGHT_CAPACITY, "Increase the flight capacity");
static const uint16_t sand[] = HOURGLASS_SAND_BINDS;
static const uint32_t flight_keys[] = HOURGLASS_FLIGHT_KEYS;
static const uint16_t flight_binds[] = HOURGLASS_FLIGHT_BINDS;
static const int16_t cell_x[] = HOURGLASS_CELL_X, cell_y[] = HOURGLASS_CELL_Y;
static const uint16_t digits[2][4][10] = {HOURGLASS_CLOCK_DIGITS, HOURGLASS_SETUP_DIGITS};

static float absolute(float value)
{
    return value < 0 ? -value : value;
}

static float norm2(float x, float y, float z)
{
    return x*x + y*y + z*z;
}

static bool inside(int row, int col)
{
    return row >= 0 && row < ROWS &&
           col >= first_col[row] && col <= last_col[row];
}

static void release_path(app_hourglass_t *app, hourglass_flight_t *flight)
{
    for (unsigned i = 1; i <= flight->steps; ++i) app->in_flight[flight->path[i]] = false;
    flight->active = false;
}

static void clear_flights(app_hourglass_t *app)
{
    for (unsigned i = 0; i < FLIGHTS; ++i)
        if (app->flights[i].active) release_path(app, &app->flights[i]);
}

static bool empty_cell(const app_hourglass_t *app, int row, int col)
{
    return inside(row, col) && !app->grains[row*WIDTH+col] && !app->in_flight[row*WIDTH+col];
}

static int downhill(const app_hourglass_t *app, int from, float x, float y, int lean)
{
    int row=from/WIDTH, col=from%WIDTH, best=-1;
    float score=-1.0e6f;
    for (int dr=-1; dr<=1; ++dr) for (int dc=-2; dc<=2; ++dc) {
        if ((!dr && (dc==-2 || dc==0 || dc==2)) || !empty_cell(app,row+dr,col+dc)) continue;
        int to=(row+dr)*WIDTH+col+dc;
        int dx=cell_x[to]-cell_x[from], dy=cell_y[to]-cell_y[from];
        if (dr && absolute(dx)>MAX_ADJACENT_X) continue;
        float fall=dx*x+dy*y;
        if (fall<1.5f) continue;
        float alignment=2*fall-absolute(dx*y-dy*x);
        if (alignment>score || (alignment==score && (dx*lean)>0)) {
            best=to;
            score=alignment;
        }
    }
    return best;
}

static int flow_step(const app_hourglass_t *app, int from, float x, float y, int lean)
{
    int next=downhill(app,from,x,y,lean);
    if (next>=0 || absolute(y)<0.4f || absolute(x)>absolute(y)*0.25f) return next;

    // A pile can spread sideways only if that route leads to an open drop.
    int row=from/WIDTH, col=from%WIDTH;
    for (int dir=lean;;dir=-dir) {
        for (int c=col+dir;empty_cell(app,row,c);c+=dir) {
            if (downhill(app,row*WIDTH+c,0,y,lean)>=0) return row*WIDTH+col+dir;
        }
        if (dir!=lean) return -1;
    }
}

static void free_flow(app_hourglass_t *app, float x, float y, uint32_t frame_us)
{
    if (x*x+y*y < 0.0225f) return;
    bool vertical=absolute(y)>=absolute(x);
    int forward=(vertical ? y : x)>=0 ? 1 : -1;
    float sideways=vertical ? x : y;
    int lean=absolute(sideways)>=0.10f ? (sideways>0 ? 1 : -1) : ((app->frame&1u) ? 1 : -1);
    int span=vertical ? ROWS : WIDTH, across=vertical ? WIDTH : ROWS;
    unsigned moves=0, slot=0;
    for (int depth=0;depth<span && moves<SAND_MOVES;++depth) {
        int v=forward>0 ? span-1-depth : depth;
        for (int index=0;index<across && moves<SAND_MOVES;++index) {
            int u=lean>0 ? across-1-index : index;
            int from=vertical ? v*WIDTH+u : u*WIDTH+v;
            if (!app->grains[from] || app->in_flight[from]) continue;
            while (slot<FLIGHTS && app->flights[slot].active) ++slot;
            if (slot==FLIGHTS) return;
            int next=flow_step(app,from,x,y,lean);
            if (next<0) continue;
            hourglass_flight_t *flight=&app->flights[slot];
            flight->path[0]=from;
            flight->steps=0;
            do {
                flight->path[++flight->steps]=next;
                app->in_flight[next]=true;
                if (flight->steps==PATH_STEPS) break;
                next=downhill(app,next,x,y,lean);
            } while (next>=0);
            app->grains[from]=0;
            app->grains[flight->path[flight->steps]]=1;
            flight->start_us=frame_us+moves*4000;
            flight->active=true;
            ++moves;
        }
    }
}

static void draw_fill(app_hourglass_t *app, unsigned filled)
{
    for (unsigned i = 0; i < CELLS; ++i) app->grains[i] = 0;
    for (unsigned i = 0; i < GRAINS - filled; ++i) app->grains[upper[i]] = 1;
    for (unsigned i = 0; i < filled; ++i) app->grains[lower[i]] = 1;
}

static void settle_flights(app_hourglass_t *app, uint32_t frame_us)
{
    for (unsigned i = 0; i < FLIGHTS; ++i) {
        hourglass_flight_t *flight = &app->flights[i];
        int duration=FLIGHT_BASE_MS+flight->steps*FLIGHT_STEP_MS;
        if (flight->active && (int32_t)(frame_us-flight->start_us)>=duration*1000)
            release_path(app,flight);
    }
}

static void show_flight(app_hourglass_t *app, unsigned i, bool visible, int x, int y)
{
    hourglass_flight_t *flight = &app->flights[i];
    const mosaico_ui_v1 *ui = app->platform->ui;
    void *ctx = ui->context;
    if (visible && (!flight->shown || flight->x != x || flight->y != y)) {
        if (ui->position(ctx, flight_keys[i], x, y) != MOSAICO_OK) return;
        flight->x = x;
        flight->y = y;
    }
    if (visible != flight->shown && ui->visible(ctx, flight_binds[i], visible) == MOSAICO_OK)
        flight->shown = visible;
}

static void render_flights(app_hourglass_t *app, uint32_t frame_us, unsigned timer_ms)
{
    for (unsigned i=0;i<FLIGHTS;++i) {
        const hourglass_flight_t *flight=&app->flights[i];
        if (!flight->active) {
            show_flight(app,i,false,0,0);
            continue;
        }
        int duration=FLIGHT_BASE_MS+flight->steps*FLIGHT_STEP_MS;
        int elapsed=(int32_t)(frame_us-flight->start_us);
        int t=elapsed>0 ? elapsed/1000 : 0;
        int progress=t*(t+duration)*flight->steps*256/(2*duration*duration);
        unsigned segment=(unsigned)progress/256;
        int fraction=progress%256;
        unsigned a=flight->path[segment], b=flight->path[segment+1];
        int x=cell_x[a]+(cell_x[b]-cell_x[a])*fraction/256;
        int y=cell_y[a]+(cell_y[b]-cell_y[a])*fraction/256;
        show_flight(app,i,true,x,y);
    }

    unsigned total_ms=app->preset*1000;
    unsigned interval=total_ms/(GRAINS*4);
    if (interval<36) interval=36;
    if (interval>205) interval=205;
    unsigned travel=total_ms/4;
    if (travel>410) travel=410;
    for (unsigned i=0;i<DROPS;++i) {
        unsigned index=timer_ms/interval;
        if (app->mode!=HOURGLASS_RUNNING || index<i) {
            show_flight(app,FLIGHTS+i,false,0,0);
            continue;
        }
        unsigned emission=(index-i)*interval;
        unsigned arrival=emission+travel < total_ms ? emission+travel : total_ms;
        if (timer_ms>=arrival) {
            show_flight(app,FLIGHTS+(index-i)%DROPS,false,0,0);
            continue;
        }
        unsigned age=timer_ms-emission, duration=arrival-emission;
        unsigned fill=arrival*GRAINS/total_ms;
        unsigned target=lower[fill ? fill-1 : 0];
        int fraction=(int)(age*age*256/(duration*duration));
        int x=cell_x[NECK_CELL]+(cell_x[target]-cell_x[NECK_CELL])*fraction/256;
        int y=cell_y[NECK_CELL]+(cell_y[target]-cell_y[NECK_CELL])*fraction/256;
        show_flight(app,FLIGHTS+(index-i)%DROPS,true,x+3,y+4);
    }
}

static bool hard_shake(app_hourglass_t *app, uint64_t now, float dx, float dy, float dz, float g2)
{
    // Opposing peaks qualify as a shake. A desk bump or a smooth turn does not.
    if (g2 < 1.96f || norm2(dx, dy, dz) < 1.21f) return false;
    uint64_t gap = now - app->impulse_at;
    if (app->impulse_at && gap >= 100000 && gap <= 650000 &&
        dx*app->impulse[0] + dy*app->impulse[1] + dz*app->impulse[2] < -0.65f) return true;
    if (!app->impulse_at || gap >= 100000) {
        app->impulse_at = now;
        app->impulse[0] = dx;
        app->impulse[1] = dy;
        app->impulse[2] = dz;
    }
    return false;
}

static void sample_motion(app_hourglass_t *app, const mosaico_acceleration *sample, uint64_t now)
{
    if (app->have_sample && sample->sample_ms == app->previous.sample_ms) return;
    bool consecutive = app->have_sample && sample->sample_ms - app->previous.sample_ms <= 150;
    float x = -sample->x_g, y = -sample->y_g, z = sample->z_g;
    float dx = sample->x_g - app->previous.x_g, dy = sample->y_g - app->previous.y_g;
    float dz = sample->z_g - app->previous.z_g;
    app->previous.x_g = sample->x_g;
    app->previous.y_g = sample->y_g;
    app->previous.z_g = sample->z_g;
    app->previous.sample_ms = sample->sample_ms;
    app->have_sample = true;
    if (!consecutive) {
        app->upright_since = 0;
        app->impulse_at = 0;
    }

    unsigned rotation = sample->rotation;
    if (app->mode == HOURGLASS_FREE && consecutive &&
        ((rotation + 360u - app->rotation) % 360u == 180u)) {
        clear_flights(app);
        // Panel auto-rotation must not turn an actual flip into an unchanged pile.
        for (unsigned i = 0; i < CELLS / 2; ++i) {
            uint8_t grain = app->grains[i];
            app->grains[i] = app->grains[CELLS - 1 - i];
            app->grains[CELLS - 1 - i] = grain;
        }
    }
    app->rotation = rotation;
    if (rotation == 90) { float old = x; x = -y; y = old; }
    else if (rotation == 180) { x = -x; y = -y; }
    else if (rotation == 270) { float old = x; x = y; y = -old; }

    float g2 = norm2(x, y, z);
    if (app->mode == HOURGLASS_RUNNING && now < app->end_at && consecutive &&
        hard_shake(app, now, dx, dy, dz, g2)) {
        app->mode = HOURGLASS_FREE;
        app->end_at = app->impulse_at = 0;
        return;
    }
    if (app->mode == HOURGLASS_ARMED) {
        if (!consecutive || g2 < 0.81f || g2 > 1.21f || y < 0.80f || absolute(z) > 0.27f ||
            norm2(dx, dy, dz) > 0.0036f) {
            app->upright_since = 0;
        } else if (!app->upright_since) {
            app->upright_since = now;
        } else if (now - app->upright_since >= UPRIGHT_US) {
            app->mode = HOURGLASS_RUNNING;
            app->end_at = now + (uint32_t)(app->preset * SECOND_US);
            app->impulse_at = 0;
        }
    }
    // Store screen-frame gravity so movement can continue between IMU samples.
    bool gravity_valid=g2>=0.25f && g2<=4.0f;
    app->gravity_x=gravity_valid ? -x : 0;
    app->gravity_y=gravity_valid ? y : 0;
}

static void action(app_hourglass_t *app, uint16_t id)
{
    if ((id == GSP_HOURGLASS_ACT_ID_SETTINGS && app->mode == HOURGLASS_FREE) ||
        (id == GSP_HOURGLASS_ACT_ID_SETTINGS_DONE && app->mode == HOURGLASS_DONE)) {
        app->mode = HOURGLASS_SETUP;
        app->invalid_duration = false;
        return;
    }
    if (id == GSP_HOURGLASS_ACT_ID_CANCEL &&
        (app->mode == HOURGLASS_ARMED || app->mode == HOURGLASS_SETUP)) {
        app->mode = HOURGLASS_FREE;
        return;
    }
    if (app->mode != HOURGLASS_SETUP) return;
    unsigned minutes = app->preset / 60, seconds = app->preset % 60;
    switch (id) {
    case GSP_HOURGLASS_ACT_ID_MINUTES_PLUS: if (minutes < MAX_MINUTES) ++minutes; break;
    case GSP_HOURGLASS_ACT_ID_MINUTES_MINUS: if (minutes) --minutes; break;
    case GSP_HOURGLASS_ACT_ID_SECONDS_PLUS: if (seconds < 59) ++seconds; break;
    case GSP_HOURGLASS_ACT_ID_SECONDS_MINUS: if (seconds) --seconds; break;
    case GSP_HOURGLASS_ACT_ID_ARM:
        app->invalid_duration = !app->preset;
        if (!app->preset) return;
        app->mode = HOURGLASS_ARMED;
        app->upright_since = app->end_at = 0;
        clear_flights(app);
        draw_fill(app, 0);
        return;
    default: return;
    }
    app->preset = minutes * 60 + seconds;
    app->invalid_duration = false;
}

static void set_digits(app_hourglass_t *app, unsigned pane, unsigned seconds)
{
    const mosaico_ui_v1 *ui = app->platform->ui;
    unsigned n[] = {seconds / 600, seconds / 60 % 10, seconds % 60 / 10, seconds % 10};
    for (unsigned i = 0; i < 4; ++i) {
        uint8_t old = app->digits[pane][i];
        if (old == n[i]) continue;
        if (old != UINT8_MAX && ui->visible(ui->context, digits[pane][i][old], false) != MOSAICO_OK)
            continue;
        app->digits[pane][i] = UINT8_MAX;
        if (ui->visible(ui->context, digits[pane][i][n[i]], true) == MOSAICO_OK)
            app->digits[pane][i] = (uint8_t)n[i];
    }
}

static void show_panels(app_hourglass_t *app)
{
    if (app->shown_mode == (int)app->mode) return;
    const mosaico_ui_v1 *ui = app->platform->ui;
    void *ctx = ui->context;
    bool setup = app->mode == HOURGLASS_SETUP;
    bool free_mode = app->mode == HOURGLASS_FREE;
    bool done = app->mode == HOURGLASS_DONE;
    if (ui->visible(ctx, GSP_HOURGLASS_BIND_GLASS, !setup) == MOSAICO_OK &&
        ui->visible(ctx, GSP_HOURGLASS_BIND_SETUP, setup) == MOSAICO_OK &&
        ui->visible(ctx, GSP_HOURGLASS_BIND_FREE_PANEL, free_mode) == MOSAICO_OK &&
        ui->visible(ctx, GSP_HOURGLASS_BIND_CLOCK, !free_mode && !setup) == MOSAICO_OK &&
        ui->visible(ctx, GSP_HOURGLASS_BIND_DONE, done) == MOSAICO_OK &&
        ui->visible(ctx, GSP_HOURGLASS_BIND_CANCEL, setup || app->mode == HOURGLASS_ARMED) == MOSAICO_OK)
        app->shown_mode = app->mode;
}

static void render(app_hourglass_t *app, unsigned seconds, int sensor, uint32_t frame_us, unsigned timer_ms)
{
    const mosaico_ui_v1 *ui = app->platform->ui;
    void *ctx = ui->context;
    bool setup = app->mode == HOURGLASS_SETUP;
    bool free_mode = app->mode == HOURGLASS_FREE;
    bool done = app->mode == HOURGLASS_DONE;

    if (setup) {
        set_digits(app, 1, app->preset);
        if (app->shown_invalid != app->invalid_duration &&
            ui->text(ctx, GSP_HOURGLASS_BIND_SETUP_HINT, app->invalid_duration ? "请设置至少1秒" : "") == MOSAICO_OK)
            app->shown_invalid = app->invalid_duration;
        show_panels(app);
        return;
    }

    const char *hint = sensor == MOSAICO_ERROR ? "传感器不可用" : "等待传感器";
    if (free_mode) {
        const char *text = sensor == MOSAICO_OK ? "自由流沙" : hint;
        if (text != app->free_status && ui->text(ctx, GSP_HOURGLASS_BIND_FREE_STATUS, text) == MOSAICO_OK)
            app->free_status = text;
    } else {
        set_digits(app, 0, seconds);
        const char *text = done ? "时间到" : app->mode == HOURGLASS_RUNNING ? "倒计时中" :
            sensor == MOSAICO_OK ? "竖放静置" : hint;
        if (text != app->time_status && ui->text(ctx, GSP_HOURGLASS_BIND_TIME_STATUS, text) == MOSAICO_OK)
            app->time_status = text;
    }

    render_flights(app, frame_us, timer_ms);
    unsigned changed = 0;
    for (unsigned step = 0; step < CELLS && changed < SAND_DRAWS; ++step) {
        unsigned i = app->scan;
        app->scan = (i+1) % CELLS;
        bool settled = app->grains[i] && !app->in_flight[i];
        if (sand[i] == UINT16_MAX || app->shown[i] == settled) continue;
        if (ui->visible(ctx, sand[i], settled) != MOSAICO_OK) return;
        app->shown[i] = settled;
        ++changed;
    }
    show_panels(app);
}

void app_hourglass_init(app_hourglass_t *app, const mosaico_platform_v1 *platform)
{
    volatile unsigned char *bytes = (volatile unsigned char *)app;
    for (unsigned i = 0; i < sizeof(*app); ++i) bytes[i] = 0;
    app->platform = platform;
    app->preset = 180;
    app->shown_mode = -1;
    for (unsigned pane = 0; pane < 2; ++pane)
        for (unsigned i = 0; i < 4; ++i) app->digits[pane][i] = UINT8_MAX;
    draw_fill(app, 0);
}

int app_hourglass_poll(app_hourglass_t *app, uint64_t now)
{
    if (now < app->next_poll) return MOSAICO_OK;
    app->next_poll = now + FRAME_US;
    uint32_t frame_us = (uint32_t)now;
    settle_flights(app, frame_us);
    const mosaico_platform_v1 *p = app->platform;
    const mosaico_ui_v1 *ui = p->ui;
    uint16_t event;
    if (ui->next_event(ui->context, &event) == MOSAICO_OK) action(app, event);
    ++app->frame;
    mosaico_acceleration sample;
    int sensor = p->acceleration(p->context, &sample);
    if (sensor == MOSAICO_OK) {
        float g2 = norm2(sample.x_g, sample.y_g, sample.z_g);
        if (g2 >= 0 && g2 <= 64.0f) sample_motion(app, &sample, now);
        else sensor = MOSAICO_ERROR;
    }
    if (sensor != MOSAICO_OK) {
        app->have_sample = false;
        app->upright_since = app->impulse_at = 0;
    }

    if (app->mode==HOURGLASS_FREE && sensor==MOSAICO_OK)
        free_flow(app,app->gravity_x,app->gravity_y,frame_us);

    unsigned seconds = app->mode == HOURGLASS_DONE ? 0 : app->preset;
    unsigned timer_ms = 0;
    if (app->mode == HOURGLASS_RUNNING) {
        if (now >= app->end_at) {
            app->mode = HOURGLASS_DONE;
            seconds = 0;
            draw_fill(app, GRAINS);
        } else {
            unsigned remaining = (uint32_t)(app->end_at - now);
            seconds = (remaining + SECOND_US - 1) / SECOND_US;
            timer_ms = (app->preset * SECOND_US - remaining) / 1000;
            unsigned elapsed_cs = timer_ms / 10;
            draw_fill(app, elapsed_cs * GRAINS / (app->preset * 100));
        }
    }
    render(app, seconds, sensor, frame_us, timer_ms);
    return MOSAICO_OK;
}
