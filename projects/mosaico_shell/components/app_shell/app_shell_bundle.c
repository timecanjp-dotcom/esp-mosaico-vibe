#include "app_shell.h"
#include "bundle_gsp.h"

#ifdef MOSAICO_COMPRESSED_SHELL_BUNDLE
#include "esp_heap_caps.h"
#include "zlib.h"
#include <string.h>
#endif

esp_err_t app_shell_bundle_config(esp_gsp_config_t *config)
{
    if (!config) return ESP_ERR_INVALID_ARG;
    *config = gsp_bundle_config();
#ifdef MOSAICO_COMPRESSED_SHELL_BUNDLE
    uint32_t size;
    if (config->bundle_size <= sizeof(size)) return ESP_ERR_INVALID_SIZE;
    memcpy(&size, config->bundle, sizeof(size));
    /* The desktop and GSP borrow this bundle for the lifetime of the process. */
    uint8_t *data = heap_caps_aligned_alloc(64, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!data) return ESP_ERR_NO_MEM;
    uLongf unpacked = size;
    const uint8_t *compressed = config->bundle;
    int result = uncompress(data, &unpacked, compressed + sizeof(size), config->bundle_size - sizeof(size));
    if (result != Z_OK || unpacked != size) {
        heap_caps_free(data);
        return ESP_FAIL;
    }
    config->bundle = data;
    config->bundle_size = size;
#endif
    return ESP_OK;
}
