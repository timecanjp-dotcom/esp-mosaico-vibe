set(APP_SDK_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../development/app-container/sdk")
idf_component_register(SRCS "app_runtime.c" INCLUDE_DIRS "include" "${APP_SDK_ROOT}")
