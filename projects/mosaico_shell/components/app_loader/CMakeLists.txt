set(APP_SDK_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../development/app-container")
idf_component_register(SRCS "app_loader.c" "app_loader_file.c" INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "${APP_SDK_ROOT}/sdk"
    REQUIRES app_runtime
    PRIV_REQUIRES espressif__elf_loader esp_system heap log)
# Input ELF is copied into this build directory; no mutation of installed app slots.
foreach(spec "probe_a;1" "probe_a;2" "probe_b;1")
    list(GET spec 0 app)
    list(GET spec 1 ver)
    set(input "${APP_SDK_ROOT}/out/${app}/${ver}/app.elf")
    if(NOT EXISTS "${input}")
        message(FATAL_ERROR "Build independent ELF probes first using build_probes.py")
    endif()
    set(output "${CMAKE_CURRENT_BINARY_DIR}/${app}_v${ver}.elf")
    configure_file("${input}" "${output}" COPYONLY)
    target_add_binary_data(${COMPONENT_LIB} "${output}" BINARY)
endforeach()
