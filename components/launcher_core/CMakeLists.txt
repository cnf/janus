idf_component_register(SRCS "launcher_core.c" "boot_history.c" "install.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_common
                       PRIV_REQUIRES app_update bootloader_support esp_hw_support esp_partition esp_rom esp_system mbedtls
                                     nvs_flash janus_policy)
