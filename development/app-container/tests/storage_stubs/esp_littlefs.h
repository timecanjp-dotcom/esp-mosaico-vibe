#pragma once
#include "esp_err.h"
#include <stdbool.h>
typedef struct { const char *base_path,*partition_label; bool format_if_mount_failed; } esp_vfs_littlefs_conf_t;
esp_err_t esp_vfs_littlefs_register(const esp_vfs_littlefs_conf_t *config);
#include "esp_partition.h"
esp_err_t esp_littlefs_format_partition(const esp_partition_t *partition);
