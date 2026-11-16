#include "app_loader.h"
#include "esp_elf.h"
#include "esp_heap_caps.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <errno.h>
#ifdef ESP_PLATFORM
#include "esp_log.h"
#define LOAD_ERROR(...) ESP_LOGE("app_loader",__VA_ARGS__)
#define LOAD_INFO(...) ESP_LOGI("app_loader",__VA_ARGS__)
#else
#define LOAD_ERROR(...) ((void)0)
#define LOAD_INFO(...) ((void)0)
#endif

#define APP_ELF_MAX_BYTES (4u * 1024u * 1024u)
typedef struct {
    esp_elf_t elf;
    mosaico_host_system_v2 host;
    const mosaico_app_v2 *app;
    unsigned publications;
} loaded_app_t;

static int publish(void *context, const mosaico_app_v2 *app)
{
    loaded_app_t *loaded = context;
    ++loaded->publications;
    if (loaded->publications != 1 || !app) return MOSAICO_ERROR;
    loaded->app = app;
    return MOSAICO_OK;
}

static void unload_file(void *driver, void *image)
{
    (void)driver;
    loaded_app_t *loaded = image;
    esp_elf_deinit(&loaded->elf);
    free(loaded);
}

static int load_impl(const struct mosaico_platform_v1 *platform,const mosaico_system_v1 *system,
                     const char *path,void **image,const mosaico_app_v2 **app)
{
    *image = NULL;
    *app = NULL;
    FILE *file = fopen(path, "rb");
    if (!file) { LOAD_ERROR("open %s failed errno=%d",path,errno);return APP_LOADER_OPEN; }
    if (fseek(file, 0, SEEK_END) != 0) { LOAD_ERROR("seek end failed errno=%d",errno);fclose(file); return APP_LOADER_SEEK; }
    long length = ftell(file);
    if (length < 52 || (unsigned long)length > APP_ELF_MAX_BYTES || fseek(file, 0, SEEK_SET)) {
        LOAD_ERROR("length/rewind failed length=%ld errno=%d",length,errno);
        fclose(file);
        return APP_LOADER_LENGTH;
    }
    uint8_t *bytes = heap_caps_aligned_alloc(4, (size_t)length, MALLOC_CAP_8BIT);
    if (!bytes) { LOAD_ERROR("ELF input allocation failed bytes=%ld",length);fclose(file); return APP_LOADER_INPUT_MEMORY; }
    bool read_ok = fread(bytes, 1, (size_t)length, file) == (size_t)length;
    int close_result = fclose(file);
    if (!read_ok || close_result != 0) { LOAD_ERROR("ELF read/close failed errno=%d",errno);free(bytes); return APP_LOADER_READ; }
    loaded_app_t *loaded = calloc(1, sizeof(*loaded));
    if (!loaded) { LOAD_ERROR("ELF context allocation failed");free(bytes); return APP_LOADER_CONTEXT_MEMORY; }
    if (esp_elf_init(&loaded->elf) != 0) {
        LOAD_ERROR("ELF init failed");
        free(bytes);
        free(loaded);
        return APP_LOADER_INIT;
    }
    int result = esp_elf_relocate(&loaded->elf, bytes, (size_t)length);
    int load_error=result ? APP_LOADER_RELOCATE : APP_LOADER_PUBLISH;
    LOAD_INFO("relocation result=%d, platform=%p",result,(const void *)platform);
    free(bytes);
    if (result == 0) {
        loaded->host.base = (mosaico_host_v2){
            .abi = MOSAICO_LIFECYCLE_ABI, .size = system ? sizeof(loaded->host) : sizeof(mosaico_host_v2),
            .context = loaded, .publish = publish,
            .platform = platform,
        };
        loaded->host.system=system;
        char *args[] = {(char *)&loaded->host};
        result = esp_elf_request(&loaded->elf, 0, 1, args);
    }
    if (result != 0 || loaded->publications != 1 || !loaded->app) {
        LOAD_ERROR("entry/descriptor failed result=%d publications=%u descriptor=%p",result,loaded->publications,loaded->app);
        unload_file(NULL, loaded);
        return load_error;
    }
    *image = loaded;
    *app = loaded->app;
    LOAD_INFO("published descriptor=%p count=%u",(const void *)loaded->app,loaded->publications);
    return MOSAICO_OK;
}

static int load_file(void *driver,const char *path,void **image,const mosaico_app_v2 **app)
{return load_impl(driver,NULL,path,image,app);}
static int load_system(void *driver,const char *path,void **image,const mosaico_app_v2 **app)
{
    const app_loader_system_context_t *services=driver;
    return load_impl(services->platform,services->system,path,image,app);
}

app_runtime_driver_t app_loader_file_driver(void)
{
    return (app_runtime_driver_t){.load = load_file, .unload = unload_file};
}
app_runtime_driver_t app_loader_platform_driver(const struct mosaico_platform_v1 *platform)
{
    return (app_runtime_driver_t){.load=load_file,.unload=unload_file,.context=(void *)platform};
}
app_runtime_driver_t app_loader_system_driver(const app_loader_system_context_t *services)
{return (app_runtime_driver_t){.load=load_system,.unload=unload_file,.context=(void*)services};}
