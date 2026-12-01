idf_component_register(SRCS "launcher_core.c" "boot_history.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_common
                       PRIV_REQUIRES app_update bootloader_support esp_partition esp_rom esp_system
                                     nvs_flash janus_policy)
