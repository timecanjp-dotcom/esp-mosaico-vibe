set(APP_SDK_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../development/app-container")
idf_component_register(SRCS "app_loader_file.c" INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "${APP_SDK_ROOT}/sdk"
    REQUIRES app_runtime
    PRIV_REQUIRES espressif__elf_loader esp_system heap log)
