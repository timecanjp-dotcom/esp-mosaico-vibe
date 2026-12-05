idf_component_register(SRCS "app_desktop.c" INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES app_shell app_display app_loader app_runtime app_transfer app_store app_storage app_platform app_orientation app_connectivity app_headphones esp-gsp
    esp_mosaico_gsp_iris esp-mosaico-bsp esp_timer esp_iris freertos log)
