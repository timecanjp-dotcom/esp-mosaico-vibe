idf_component_register(SRCS "main.c" "layout_probe.c" PRIV_REQUIRES app_receiver app_shutter esp_iris
    esp_mosaico_app_recovery nvs_flash log mbedtls)
