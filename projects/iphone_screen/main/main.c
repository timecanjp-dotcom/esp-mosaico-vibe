#include "app_receiver.h"
#include "app_shutter.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "iris_ota_support.h"
#include "nvs_flash.h"
#include "layout_probe.h"

void app_main(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    /* Do not erase NVS automatically on failure: it can contain user state. */
    ESP_ERROR_CHECK(nvs_flash_init());
    iris_ota_support_start();
    ESP_ERROR_CHECK(layout_probe_start());
    const esp_err_t err = app_receiver_start();
    if (err != ESP_OK) {
        ESP_LOGE("iphone_screen", "Startup failed: %s; Recovery remains available",
                 esp_err_to_name(err));
        return;
    }
    const esp_err_t shutter_err = app_shutter_start();
    if (shutter_err != ESP_OK)
        ESP_LOGE("iphone_screen", "Bluetooth shutter unavailable: %s; video remains active",
                 esp_err_to_name(shutter_err));
    /* Panel first presentation and AP/server startup succeeded. This marker
     * accepts application startup, not end-to-end iPhone acceptance. */
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_mark_healthy());
}
