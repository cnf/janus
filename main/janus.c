#include <stdio.h>

#include "board.h"
#include "esp_app_desc.h"
#include "esp_err.h"
#include "esp_log.h"
#include "launcher_core.h"
#include "ui.h"

static const char *TAG = "janus";

void app_main(void)
{
    ESP_LOGI(TAG, "Janus launcher on %s", board_name());
    ESP_ERROR_CHECK(board_init());
    launcher_core_log_running();
    launcher_core_boot_history();

    launcher_guest_t guests[LAUNCHER_MAX_GUESTS];
    int count = launcher_core_scan_guests(guests, LAUNCHER_MAX_GUESTS);
    int selected = launcher_core_selected_slot();

    char footer[48];
    snprintf(footer, sizeof(footer), "Janus %s", esp_app_get_description()->version);

    for (;;) {
        int slot = ui_run_menu(guests, count, selected, footer);
        ESP_LOGI(TAG, "menu picked ota_%d", slot);
        launcher_core_boot_guest((uint8_t)slot); // returns only on error
        ESP_LOGE(TAG, "boot of ota_%d failed, back to the menu", slot);
    }
}
