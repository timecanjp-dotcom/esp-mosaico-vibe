function(generate_catalog_scene python ui_dir scene_var)
    set(scene "${CMAKE_CURRENT_BINARY_DIR}/catalog_scene.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${ui_dir}/main.json" "${ui_dir}/catalog_scene.py")
    execute_process(COMMAND "${python}" "${ui_dir}/catalog_scene.py" "${ui_dir}/main.json" "${scene}"
        COMMAND_ERROR_IS_FATAL ANY)
    set(${scene_var} "${scene}" PARENT_SCOPE)
endfunction()
