idf_component_register(SRCS "app_store.c" "app_store_transaction.c" "app_store_uninstall.c" "app_store_catalog.c" "app_store_hash.c" INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "private" PRIV_REQUIRES mbedtls)
