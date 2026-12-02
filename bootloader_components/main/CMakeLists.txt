# Overrides the stock second-stage bootloader's `main` component.
# Built twice from this source: by the launcher build (its IDF) and by tools/bootloader, pinned to
# the oldest guest IDF (v5.5.2, OrcSDR) - that one goes on the device. Keep to APIs present in both.
idf_component_register(SRCS "bootloader_start.c"
                       PRIV_INCLUDE_DIRS "../../components/janus_policy/include"
                       REQUIRES bootloader bootloader_support spi_flash esp_app_format)

# Use the default linker scripts
idf_build_get_property(scripts BOOTLOADER_LINKER_SCRIPT)
target_linker_script(${COMPONENT_LIB} INTERFACE "${scripts}")
