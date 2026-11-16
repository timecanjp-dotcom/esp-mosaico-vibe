idf_component_register(SRCS "app_shell.c" "app_shell_bundle.c" INCLUDE_DIRS "include"
    REQUIRES esp-gsp app_runtime PRIV_REQUIRES app_navigation)
# The shell's own UI is embedded; existing ui_apps storage is untouched.
gsp_add_bundle(${COMPONENT_LIB} SCENES "ui/main.json" PIXEL_FORMAT rgb565 SYMBOL bundle)
