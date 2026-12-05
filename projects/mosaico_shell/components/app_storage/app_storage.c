#include "app_storage.h"
#include "esp_littlefs.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "lfs.h"

#ifdef MOSAICO_HAS_BUNDLED_APPS
int app_storage_seed(const char *root, const unsigned char *bytes, size_t length);
extern const unsigned char bundled_apps_start[], bundled_apps_end[];
#endif

static esp_err_t finish_mount(esp_err_t result)
{
#ifdef MOSAICO_HAS_BUNDLED_APPS
    if (result==ESP_OK) {
        int seeded=app_storage_seed(APP_STORAGE_ROOT,bundled_apps_start,
                                    (size_t)(bundled_apps_end-bundled_apps_start));
        if (seeded!=0) ESP_LOGE("app_storage","Could not initialize bundled apps: %d",seeded);
        else ESP_LOGI("app_storage","Bundled apps ready");
    }
#endif
    return result;
}

enum {
    STORAGE_AFTER_4M_OFFSET = 0x610000, STORAGE_AFTER_4M_BYTES = 0x8f0000,
    STORAGE_AFTER_5M_OFFSET = 0x710000, STORAGE_AFTER_5M_BYTES = 0x7f0000,
    STORAGE_BLOCK_SIZE = 4096,
};

/* The VFS wrapper maps all LittleFS mount errors to ESP_FAIL. Probe the same
 * partition read-only so I/O and allocation failures cannot trigger a format. */
static int probe_read(const struct lfs_config *config,lfs_block_t block,lfs_off_t offset,
                      void *buffer,lfs_size_t size)
{
    const esp_partition_t *partition=config->context;
    if (block>=partition->size/STORAGE_BLOCK_SIZE ||
        offset>STORAGE_BLOCK_SIZE || size>STORAGE_BLOCK_SIZE-offset)
        return LFS_ERR_CORRUPT;
    return esp_partition_read(partition,block*STORAGE_BLOCK_SIZE+offset,buffer,size)==ESP_OK
        ? LFS_ERR_OK : LFS_ERR_IO;
}

static int probe_prog(const struct lfs_config *config,lfs_block_t block,lfs_off_t offset,
                      const void *buffer,lfs_size_t size)
{
    (void)config;(void)block;(void)offset;(void)buffer;(void)size;
    return LFS_ERR_IO;
}

static int probe_erase(const struct lfs_config *config,lfs_block_t block)
{
    (void)config;(void)block;
    return LFS_ERR_IO;
}

static int probe_sync(const struct lfs_config *config)
{
    (void)config;
    return LFS_ERR_IO;
}

static int probe_mount(const esp_partition_t *partition)
{
    const struct lfs_config config={
        .context=(void *)partition,.read=probe_read,.prog=probe_prog,
        .erase=probe_erase,.sync=probe_sync,
        .read_size=CONFIG_LITTLEFS_READ_SIZE,.prog_size=CONFIG_LITTLEFS_WRITE_SIZE,
        .block_size=STORAGE_BLOCK_SIZE,.cache_size=CONFIG_LITTLEFS_CACHE_SIZE,
        .lookahead_size=CONFIG_LITTLEFS_LOOKAHEAD_SIZE,.block_cycles=CONFIG_LITTLEFS_BLOCK_CYCLES,
    };
    lfs_t fs;
    int result=lfs_mount(&fs,&config);
    if (result==LFS_ERR_OK) lfs_unmount(&fs);
    return result;
}

esp_err_t app_storage_mount(void)
{
    const esp_partition_t *partition=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
        ESP_PARTITION_SUBTYPE_DATA_LITTLEFS,"app_store");
    if (!partition ||
        !((partition->address == STORAGE_AFTER_4M_OFFSET && partition->size == STORAGE_AFTER_4M_BYTES) ||
          (partition->address == STORAGE_AFTER_5M_OFFSET && partition->size == STORAGE_AFTER_5M_BYTES)))
        return ESP_ERR_INVALID_STATE;
    esp_vfs_littlefs_conf_t config={.base_path=APP_STORAGE_ROOT,.partition_label="app_store",
        .format_if_mount_failed=false};
    esp_err_t result=esp_vfs_littlefs_register(&config);
    if (result==ESP_OK) return finish_mount(ESP_OK);
    if (result!=ESP_FAIL) return result;
    int probe=probe_mount(partition);
    if (probe==LFS_ERR_CORRUPT) {
        ESP_LOGW("app_storage","LittleFS corruption confirmed; formatting app_store erases its existing apps, photos and recordings");
        result=esp_littlefs_format_partition(partition);
        if (result!=ESP_OK) return result;
        ESP_LOGI("app_storage","app_store format complete");
    } else if (probe!=LFS_ERR_OK) {
        ESP_LOGE("app_storage","LittleFS probe failed (%d); no format attempted",probe);
        return probe==LFS_ERR_NOMEM ? ESP_ERR_NO_MEM : ESP_FAIL;
    }
    return finish_mount(esp_vfs_littlefs_register(&config));
}
