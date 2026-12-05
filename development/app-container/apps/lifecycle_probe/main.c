#include "mosaico_app_v2.h"

static struct { unsigned running, draining, polls; } state;
static int start(void **context)
{
    if (state.running) return MOSAICO_ERROR;
    state.running=1; state.draining=0; state.polls=0;
    *context=&state;
    return MOSAICO_OK;
}
static int poll_app(void *context)
{
    if (context!=&state || !state.running) return MOSAICO_ERROR;
    ++state.polls;
    return MOSAICO_OK;
}
static int stop(void *context)
{
    if (context!=&state) return MOSAICO_ERROR;
    if (!state.running) return MOSAICO_OK;
    if (!state.draining++) return MOSAICO_BUSY;
    state.running=0;
    return MOSAICO_OK;
}
static const mosaico_app_v2 app={
    .abi=MOSAICO_LIFECYCLE_ABI, .size=sizeof(mosaico_app_v2),
    .app_id="lifecycle_probe", .version=1,
    .start=start, .poll=poll_app, .stop=stop,
};
int app_main(int argc, char **argv)
{
    if (argc!=1 || !argv || !argv[0]) return MOSAICO_ERROR;
    const mosaico_host_v2 *host=(const void *)argv[0];
    if (host->abi!=MOSAICO_LIFECYCLE_ABI || host->size<sizeof(*host) || !host->publish)
        return MOSAICO_ERROR;
    return host->publish(host->context,&app);
}
