idf_component_register(SRCS "app_transfer.c" "app_transfer_rpc.c" INCLUDE_DIRS "include"
    REQUIRES app_store esp_common PRIV_REQUIRES esp_iris esp_hw_support freertos)
