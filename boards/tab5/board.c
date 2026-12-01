#include "board.h"

const char *board_name(void)
{
    return "M5Stack Tab5";
}

esp_err_t board_init(void)
{
    // Display + touch bring-up arrives with the menu UI (phase 3).
    return ESP_OK;
}
