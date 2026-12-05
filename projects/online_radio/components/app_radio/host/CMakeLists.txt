cmake_minimum_required(VERSION 3.20)
project(radio_backend LANGUAGES C)
get_filename_component(WORKSPACE "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)
if(NOT ESP_GSP_COMPONENT_DIR)
 set(ESP_GSP_COMPONENT_DIR "${WORKSPACE}/projects/mosaico_shell/managed_components/espressif__esp-gsp")
endif()
add_subdirectory("${ESP_GSP_COMPONENT_DIR}/tools/sim_bridge" sim_bridge)
gsp_add_backend(radio_backend SOURCES ../app_radio.c platform_pc.c
 INCLUDE_DIRECTORIES ../include "${WORKSPACE}/development/app-container/sdk"
 SCENES ../ui/main.json)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_target(radio_ui_ids
 COMMAND "${Python3_EXECUTABLE}" "${WORKSPACE}/projects/online_radio/tools/prepare_ui.py"
 --api "${CMAKE_CURRENT_BINARY_DIR}/radio_backend_assets/bundle_gsp.api.json" --output "${CMAKE_CURRENT_BINARY_DIR}"
 DEPENDS radio_backend_bundle VERBATIM)
add_dependencies(radio_backend radio_ui_ids)
target_include_directories(radio_backend PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
