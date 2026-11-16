#include "app_runtime.h"
#include <stdlib.h>
#include <string.h>

struct app_runtime {
    app_runtime_driver_t driver;
    app_runtime_state_t state;
    void *image;
    const mosaico_app_v2 *app;
    void *app_context;
};

app_runtime_t *app_runtime_create(const app_runtime_driver_t *driver)
{
    if (!driver || !driver->load || !driver->unload) return NULL;
    app_runtime_t *runtime = calloc(1, sizeof(*runtime));
    if (runtime) runtime->driver = *driver;
    return runtime;
}

int app_runtime_destroy(app_runtime_t *runtime)
{
    if (!runtime) return MOSAICO_ERROR;
    if (runtime->image) return MOSAICO_BUSY;
    free(runtime);
    return MOSAICO_OK;
}

app_runtime_state_t app_runtime_state(const app_runtime_t *runtime)
{
    return runtime ? runtime->state : APP_RUNTIME_HOME;
}

int app_runtime_close(app_runtime_t *runtime)
{
    if (!runtime) return MOSAICO_ERROR;
    if (!runtime->image) return MOSAICO_OK;
    runtime->state = APP_RUNTIME_STOPPING;
    int result = runtime->app->stop(runtime->app_context);
    if (result != MOSAICO_OK) return result;
    runtime->driver.unload(runtime->driver.context, runtime->image);
    runtime->image = NULL;
    runtime->app = NULL;
    runtime->app_context = NULL;
    runtime->state = APP_RUNTIME_HOME;
    return MOSAICO_OK;
}

int app_runtime_open(app_runtime_t *runtime, const char *path, const char *id, uint32_t version)
{
    if (!runtime || !path || !id || !*id || !version) return MOSAICO_ERROR;
    if (runtime->image) return MOSAICO_BUSY;
    void *image = NULL;
    const mosaico_app_v2 *app = NULL;
    int result = runtime->driver.load(runtime->driver.context, path, &image, &app);
    if (result != MOSAICO_OK) return result;
    if (!image || !app || app->abi != MOSAICO_LIFECYCLE_ABI || app->size < sizeof(*app)
            || !app->app_id || strcmp(id, app->app_id) || version != app->version
            || !app->start || !app->poll || !app->stop) {
        if (image) runtime->driver.unload(runtime->driver.context, image);
        return MOSAICO_ERROR;
    }
    runtime->image = image;
    runtime->app = app;
    runtime->state = APP_RUNTIME_ACTIVE;
    result = app->start(&runtime->app_context);
    if (result != MOSAICO_OK) {
        /* Partial startup can still own tasks. stop must drain them before
         * code is freed; failed cleanup leaves the runtime STOPPING. */
        (void)app_runtime_close(runtime);
    }
    return result;
}

int app_runtime_poll(app_runtime_t *runtime)
{
    if (!runtime) return MOSAICO_ERROR;
    if (runtime->state == APP_RUNTIME_STOPPING) return app_runtime_close(runtime);
    if (!runtime->image) return MOSAICO_OK;
    int result = runtime->app->poll(runtime->app_context);
    if (result != MOSAICO_OK) (void)app_runtime_close(runtime);
    return result;
}
