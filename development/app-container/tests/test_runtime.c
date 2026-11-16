#include "app_runtime.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* This fixture supplies a loader; tests compile the production C runtime. */
static struct {
    mosaico_app_v2 app;
    int load_result, start_result, stop_result, poll_result;
    int loads, starts, polls, stops, unloads;
} fixture;

static int start(void **context) { ++fixture.starts; *context=&fixture; return fixture.start_result; }
static int poll_app(void *context) { assert(context==&fixture); ++fixture.polls; return fixture.poll_result; }
static int stop(void *context) { assert(context==&fixture); ++fixture.stops; return fixture.stop_result; }
static int load(void *driver, const char *path, void **image, const mosaico_app_v2 **app)
{
    assert(driver==&fixture && strcmp(path,"/apps/a/1/app.elf")==0);
    ++fixture.loads;
    if (fixture.load_result) return fixture.load_result;
    *image=&fixture; *app=&fixture.app;
    return MOSAICO_OK;
}
static void unload(void *driver, void *image)
{
    assert(driver==&fixture && image==&fixture);
    ++fixture.unloads;
}
static app_runtime_t *create(void)
{
    memset(&fixture,0,sizeof(fixture));
    fixture.app=(mosaico_app_v2){.abi=2,.size=sizeof(mosaico_app_v2),.app_id="a",.version=1,
        .start=start,.poll=poll_app,.stop=stop};
    app_runtime_driver_t driver={.context=&fixture,.load=load,.unload=unload};
    app_runtime_t *runtime=app_runtime_create(&driver);
    assert(runtime);
    return runtime;
}
static int open_app(app_runtime_t *runtime) { return app_runtime_open(runtime,"/apps/a/1/app.elf","a",1); }

static void normal_reopen(void)
{
    app_runtime_t *r=create();
    assert(open_app(r)==0);
    assert(app_runtime_state(r)==APP_RUNTIME_ACTIVE);
    assert(open_app(r)==MOSAICO_BUSY && fixture.loads==1);
    assert(app_runtime_destroy(r)==MOSAICO_BUSY);
    assert(app_runtime_poll(r)==0 && fixture.polls==1);
    assert(app_runtime_close(r)==0 && fixture.unloads==1);
    assert(app_runtime_state(r)==APP_RUNTIME_HOME);
    assert(open_app(r)==0);
    assert(app_runtime_close(r)==0 && fixture.unloads==2);
    assert(app_runtime_destroy(r)==0);
}
static void delayed_and_failed_stop(void)
{
    app_runtime_t *r=create(); assert(open_app(r)==0);
    fixture.stop_result=MOSAICO_BUSY;
    assert(app_runtime_close(r)==MOSAICO_BUSY && fixture.unloads==0);
    assert(app_runtime_state(r)==APP_RUNTIME_STOPPING);
    assert(open_app(r)==MOSAICO_BUSY);
    assert(app_runtime_poll(r)==MOSAICO_BUSY && fixture.polls==0);
    fixture.stop_result=MOSAICO_ERROR;
    assert(app_runtime_poll(r)==MOSAICO_ERROR && fixture.unloads==0);
    assert(app_runtime_destroy(r)==MOSAICO_BUSY);
    fixture.stop_result=0;
    assert(app_runtime_poll(r)==0 && fixture.unloads==1);
    assert(app_runtime_destroy(r)==0);
}
static void partial_start_failure(void)
{
    app_runtime_t *r=create(); fixture.start_result=MOSAICO_ERROR; fixture.stop_result=MOSAICO_BUSY;
    assert(open_app(r)==MOSAICO_ERROR && fixture.starts==1 && fixture.stops==1);
    assert(app_runtime_state(r)==APP_RUNTIME_STOPPING && fixture.unloads==0);
    fixture.stop_result=0;
    assert(app_runtime_close(r)==0 && fixture.unloads==1);
    assert(app_runtime_destroy(r)==0);
}
static void invalid_descriptor(void)
{
    app_runtime_t *r=create(); fixture.app.abi=1;
    assert(open_app(r)==MOSAICO_ERROR && fixture.starts==0 && fixture.unloads==1);
    fixture.app.abi=2; fixture.app.version=2;
    assert(open_app(r)==MOSAICO_ERROR && fixture.starts==0 && fixture.unloads==2);
    fixture.app.version=1; fixture.app.stop=NULL;
    assert(open_app(r)==MOSAICO_ERROR && fixture.starts==0 && fixture.unloads==3);
    assert(app_runtime_destroy(r)==0);
}
static void failed_poll_and_load(void)
{
    app_runtime_t *r=create(); fixture.load_result=MOSAICO_ERROR;
    assert(open_app(r)==MOSAICO_ERROR && fixture.starts==0 && fixture.unloads==0);
    fixture.load_result=0; assert(open_app(r)==0);
    fixture.poll_result=MOSAICO_ERROR; fixture.stop_result=MOSAICO_BUSY;
    assert(app_runtime_poll(r)==MOSAICO_ERROR && fixture.unloads==0);
    fixture.stop_result=0; assert(app_runtime_poll(r)==0 && fixture.unloads==1);
    assert(app_runtime_destroy(r)==0);
}
int main(void)
{
    normal_reopen(); delayed_and_failed_stop(); partial_start_failure();
    invalid_descriptor(); failed_poll_and_load();
    puts("Runtime: reopen, identity/ABI rejection, delayed/failed stop, partial startup and poll failure passed");
    return 0;
}
