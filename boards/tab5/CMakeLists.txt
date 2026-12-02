idf_component_register(SRCS "board.c"
                       INCLUDE_DIRS "include"
                       REQUIRES lvgl__lvgl
                       PRIV_REQUIRES espressif__m5stack_tab5 esp_lcd esp_hw_support)
# Swap esp_lvgl_port's flash-resident DSI callback for an IRAM one (see board.c).
target_link_libraries(${COMPONENT_LIB} INTERFACE
                      "-Wl,--wrap=esp_lcd_dpi_panel_register_event_callbacks")
