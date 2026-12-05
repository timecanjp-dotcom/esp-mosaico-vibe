cmake_minimum_required(VERSION 3.16)
set(MOSAICO_UTILS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../submodule/esp-mosaico-utils")
set(MOSAICO_BSP_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../submodule/esp-mosaico-bsp")
if(NOT SDKCONFIG)
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
endif()
if(NOT SDKCONFIG_DEFAULTS)
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.application.defaults")
endif()
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/gsp_compiler.cmake")
list(APPEND EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../iphone_screen/components/app_shutter"
    "${MOSAICO_UTILS_ROOT}/esp-mosaico-vibe-mode/components/esp_mosaico_app_recovery"
    "${MOSAICO_UTILS_ROOT}/mosaico-tools/components/esp_mosaico_gsp_iris"
)
if(MOSAICO_OFFLINE_DEPS OR "$ENV{MOSAICO_OFFLINE_DEPS}" STREQUAL "1")
    list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/.offline-deps")
endif()
include("${MOSAICO_UTILS_ROOT}/esp-mosaico-vibe-mode/cmake/mosaico_idf_project.cmake")
project(mosaico_shell VERSION 1.1.0)
include("${CMAKE_CURRENT_LIST_DIR}/cmake/audio_http_buffer.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/compact_container.cmake")
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/system_update.cmake")
# Persistent packages/data are never delivered as a normal firmware resource.
# The startup recovery check owns initialization of this partition.
get_property(mosaico_shell_update_labels GLOBAL PROPERTY MOSAICO_SYSTEM_UPDATE_DATA_LABELS)
if("app_store" IN_LIST mosaico_shell_update_labels)
    message(FATAL_ERROR "app_store must not be overwritten by firmware updates")
endif()
