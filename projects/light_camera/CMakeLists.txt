cmake_minimum_required(VERSION 3.20)
project(light_camera_container LANGUAGES NONE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_target(app_elf
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_app.py"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
# This application is a container ELF, never a standalone firmware image.
