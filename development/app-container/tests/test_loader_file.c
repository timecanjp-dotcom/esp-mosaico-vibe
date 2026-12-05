#include "app_loader.h"
#include "esp_elf.h"
#include "mosaico_platform_v1.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Fake only the architecture-specific loader. Exercise real file I/O,
 * adapter ownership and the production lifecycle together under ASan. */
static int mode, initialized, deinitialized, starts, stops;
static const mosaico_host_v2 *published_host;
static app_loader_system_context_t services;
static int start(void **context) { ++starts; *context=&starts; return 0; }
static int poll_app(void *context) { assert(context==&starts); return 0; }
static int stop(void *context) { assert(context==&starts); return ++stops==1 ? MOSAICO_BUSY : 0; }
static const mosaico_app_v2 descriptor={.abi=2,.size=sizeof(mosaico_app_v2),
    .app_id="file_probe",.version=1,.start=start,.poll=poll_app,.stop=stop};
int esp_elf_init(esp_elf_t *elf) { ++initialized; elf->initialized=1; return 0; }
int esp_elf_relocate(esp_elf_t *elf, const uint8_t *bytes, size_t length)
{
    assert(elf->initialized && bytes && length>=52);
    return mode==1 ? -1 : 0;
}
int esp_elf_request(esp_elf_t *elf, int opt, int argc, char **argv)
{
    (void)opt;
    assert(elf->initialized && argc==1);
    const mosaico_host_v2 *host=(const void *)argv[0];
    assert(host->abi==2 && host->platform==services.platform);
    assert(host->size==(services.system ? sizeof(mosaico_host_system_v2) : sizeof(*host)));
    assert(mosaico_system_services(host)==services.system);
    if (mode==2) return 0; /* entry did not publish */
    assert(host->publish(host->context,&descriptor)==0);
    published_host=host;
    if (mode==3) assert(host->publish(host->context,&descriptor)!=0);
    return 0;
}
void esp_elf_deinit(esp_elf_t *elf) { assert(elf->initialized); ++deinitialized; }

int main(int argc, char **argv)
{
    assert(argc==2);
    app_runtime_driver_t driver=app_loader_system_driver(&services);
    app_runtime_t *runtime=app_runtime_create(&driver);
    assert(runtime);
    assert(app_runtime_open(runtime,"/does-not-exist/app.elf","file_probe",1)==APP_LOADER_OPEN);
    assert(initialized==0);
    for (mode=1;mode<=3;++mode) {
        assert(app_runtime_open(runtime,argv[1],"file_probe",1)==(mode==1 ? APP_LOADER_RELOCATE : APP_LOADER_PUBLISH));
        assert(starts==0 && initialized==deinitialized);
    }
    mode=0;
    assert(app_runtime_open(runtime,argv[1],"file_probe",1)==0);
    assert(published_host->abi==2); /* host table survives entry return */
    assert(app_runtime_close(runtime)==MOSAICO_BUSY);
    assert(initialized==deinitialized+1);
    assert(app_runtime_poll(runtime)==0 && initialized==deinitialized);
    const mosaico_platform_v1 platform={.abi=MOSAICO_PLATFORM_ABI,.size=sizeof(platform)};
    const mosaico_system_v1 system={.abi=MOSAICO_SYSTEM_ABI,.size=sizeof(system)};
    services=(app_loader_system_context_t){.platform=&platform,.system=&system};
    assert(app_runtime_open(runtime,argv[1],"file_probe",1)==0);
    assert(app_runtime_close(runtime)==0 && initialized==deinitialized);
    assert(app_runtime_destroy(runtime)==0);
    puts("File loader: missing file, relocation failure, missing/duplicate descriptor, host lifetime and deferred unload passed");
    return 0;
}
