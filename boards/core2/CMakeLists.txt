idf_component_register(SRCS "board.c"
                       INCLUDE_DIRS "include"
                       REQUIRES lvgl__lvgl
                       PRIV_REQUIRES espressif__m5stack_core_2)
