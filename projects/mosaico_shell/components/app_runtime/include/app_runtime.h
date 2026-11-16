#pragma once
#include "mosaico_app_v2.h"

typedef struct app_runtime app_runtime_t;
typedef enum { APP_RUNTIME_HOME, APP_RUNTIME_ACTIVE, APP_RUNTIME_STOPPING } app_runtime_state_t;
typedef struct {
    /* load owns partial-failure cleanup. On success image and descriptor must
     * remain alive until unload. unload must never fail or call app code. */
    int (*load)(void *driver, const char *path, void **image, const mosaico_app_v2 **app);
    void (*unload)(void *driver, void *image);
    void *context;
} app_runtime_driver_t;

app_runtime_t *app_runtime_create(const app_runtime_driver_t *driver);
/* Returns BUSY and retains the instance if an image is still loaded. */
int app_runtime_destroy(app_runtime_t *runtime);
int app_runtime_open(app_runtime_t *runtime, const char *path, const char *app_id, uint32_t version);
int app_runtime_poll(app_runtime_t *runtime);
/* Retry on the owner task until OK. No forced task deletion or code freeing. */
int app_runtime_close(app_runtime_t *runtime);
app_runtime_state_t app_runtime_state(const app_runtime_t *runtime);
