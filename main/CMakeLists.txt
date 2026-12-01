# board component = boards/<BOARD> (component name is the dir name), published by the root CMakeLists
idf_build_get_property(board JANUS_BOARD)

idf_component_register(SRCS "janus.c" "ui.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES launcher_core esp_app_format freertos ${board})
