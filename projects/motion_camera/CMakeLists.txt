cmake_minimum_required(VERSION 3.20)
project(motion_camera LANGUAGES NONE)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
add_custom_target(motion_camera_package ALL
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_app.py"
            --output "${CMAKE_CURRENT_BINARY_DIR}/package"
    VERBATIM)
