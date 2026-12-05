cmake_minimum_required(VERSION 3.20)
project(spirit_level LANGUAGES NONE)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)

set(package "${CMAKE_CURRENT_BINARY_DIR}/package")
add_custom_target(spirit_level_package ALL
    COMMAND "${CMAKE_COMMAND}" -E rm -f "${package}/manifest.json"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_app.py"
            --output "${package}"
    BYPRODUCTS "${package}/manifest.json" "${package}/app.elf"
    VERBATIM)
