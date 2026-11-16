cmake_minimum_required(VERSION 3.20)
project(shell_backend LANGUAGES C)
if(NOT ESP_GSP_COMPONENT_DIR)
    set(ESP_GSP_COMPONENT_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../managed_components/espressif__esp-gsp")
endif()
add_subdirectory("${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge" sim_bridge)
gsp_add_backend(shell_backend
    SOURCES ../app_shell.c ../../app_navigation/app_navigation.c platform_pc.c
    INCLUDE_DIRECTORIES ../include ../../app_navigation/include ../../../../../development/app-container/sdk
    SCENES ../ui/main.json)
