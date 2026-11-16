#include "app_loader.h"
#include "mosaico_app.h"
#include "esp_elf.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

#if !CONFIG_ELF_LOADER_LOAD_PSRAM || !CONFIG_SPIRAM_XIP_FROM_PSRAM
#error "The S31 loader proof requires PSRAM loading and XiP"
#endif
#ifdef CONFIG_SPIRAM_PRE_CONFIGURE_MEMORY_PROTECTION
#error "The S31 default PSRAM heap is non-executable; use the loader build helper"
#endif

extern const uint8_t a1_start[] asm("_binary_probe_a_v1_elf_start");
extern const uint8_t a1_end[] asm("_binary_probe_a_v1_elf_end");
extern const uint8_t a2_start[] asm("_binary_probe_a_v2_elf_start");
extern const uint8_t a2_end[] asm("_binary_probe_a_v2_elf_end");
extern const uint8_t b1_start[] asm("_binary_probe_b_v1_elf_start");
extern const uint8_t b1_end[] asm("_binary_probe_b_v1_elf_end");
/* Probe runs serially in app_main; report state is private to this component. */
static unsigned reports;
static unsigned reported_version;
static const char *expected_id;
static bool matched;
static void report(const char *id, uint32_t version)
{
    ++reports;
    reported_version = version;
    matched = strcmp(id, expected_id) == 0;
}
static esp_err_t run(const uint8_t *begin, const uint8_t *end, const char *id, unsigned version)
{
    esp_elf_t *elf = calloc(1, sizeof(*elf));
    size_t size = (size_t)(end - begin);
    uint8_t *aligned = heap_caps_aligned_alloc(4, size, MALLOC_CAP_8BIT);
    if (!elf || !aligned) { free(elf); free(aligned); return ESP_ERR_NO_MEM; }
    memcpy(aligned, begin, size);
    int err = esp_elf_init(elf);
    if (err != 0) { free(aligned); free(elf); return ESP_FAIL; }
    err = esp_elf_relocate(elf, aligned, size);
    free(aligned);
    if (err == 0) {
        ESP_LOGI("app_loader", "%s v%u: base=0x%lx, entry=%p", id, version,
                 (unsigned long)esp_elf_runtime_base(elf), (void *)elf->entry);
        mosaico_host_v1 host = {.abi = MOSAICO_APP_ABI, .size = sizeof(host), .report = report};
        char *args[] = {(char *)&host};
        reports = 0; matched = false; expected_id = id;
        err = esp_elf_request(elf, 0, 1, args);
        if (reports != 1 || !matched || reported_version != version) err = -1;
    }
    /* Probes are synchronous and have no tasks/callbacks after entry returns. */
    esp_elf_deinit(elf); free(elf);
    ESP_LOGI("app_loader", "%s v%u: %s", id, version, err == 0 ? "PASS" : "FAIL");
    return err == 0 ? ESP_OK : ESP_FAIL;
}
esp_err_t app_loader_probe(void)
{
    esp_err_t err = run(a1_start,a1_end,"probe_a",1);
    if (err == ESP_OK) err = run(b1_start,b1_end,"probe_b",1);
    if (err == ESP_OK) err = run(a2_start,a2_end,"probe_a",2);
    if (err == ESP_OK) err = run(b1_start,b1_end,"probe_b",1);
    return err;
}
