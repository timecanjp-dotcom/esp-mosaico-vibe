#include "app_desktop.h"
#include "app_storage.h"
#include "app_store.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "iris_ota_support.h"
#include "nvs_flash.h"
#include <stdlib.h>
void app_main(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    ESP_ERROR_CHECK(nvs_flash_init());
    iris_ota_support_start();
    esp_err_t err = app_storage_mount();
    if (err != ESP_OK) {
        ESP_LOGE("mosaico_shell", "App storage unavailable: %s; data retained, Recovery available",
                 esp_err_to_name(err));
        return;
    }
    app_store_record_t *record=calloc(1,sizeof(*record));
    if (!record) { ESP_LOGE("mosaico_shell","No memory for app catalog");return; }
    int found=app_store_read_active(APP_STORAGE_ROOT,"mirror",record);
    if (found!=APP_STORE_OK && found!=APP_STORE_NOT_FOUND) {
        ESP_LOGE("mosaico_shell","App catalog validation failed (%d); files retained",found);
    }
    app_desktop_mirror_t mirror={.app_id=record->app_id,.executable=record->executable,
        .version=record->version};
    err = app_desktop_start(found==APP_STORE_OK ? &mirror : NULL,
                            found!=APP_STORE_OK && found!=APP_STORE_NOT_FOUND);
    free(record); /* Desktop copied identity/path before starting callbacks. */
    if (err != ESP_OK) {
        ESP_LOGE("mosaico_shell", "Desktop startup failed: %s; Recovery remains available",
                 esp_err_to_name(err));
        return;
    }
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_mark_healthy());
}
