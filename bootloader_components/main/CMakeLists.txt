# Overrides the stock second-stage bootloader's `main` component.
# Built with the app's IDF for now (6.1); final target is a separate build pinned to the oldest
# guest IDF (5.5.2, OrcSDR). Keep the code to APIs present in both.
idf_component_register(SRCS "bootloader_start.c"
                       PRIV_INCLUDE_DIRS "../../components/janus_policy/include"
                       REQUIRES bootloader bootloader_support spi_flash esp_app_format)

# Use the default linker scripts
idf_build_get_property(scripts BOOTLOADER_LINKER_SCRIPT)
target_linker_script(${COMPONENT_LIB} INTERFACE "${scripts}")
