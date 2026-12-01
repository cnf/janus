#include <stdio.h>

#include "board.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "launcher_core.h"
#include "ui.h"

static const char *TAG = "janus";

void app_main(void)
{
    ESP_LOGI(TAG, "Janus launcher on %s", board_name());
    ESP_ERROR_CHECK(board_init());
    ui_show_placeholder();
    launcher_core_log_running();
    launcher_core_boot_history();

    launcher_guest_t guests[LAUNCHER_MAX_GUESTS];
    int count = launcher_core_scan_guests(guests, LAUNCHER_MAX_GUESTS);
    if (count == 0) {
        ESP_LOGW(TAG, "no guests installed");
        return;
    }

    // Phase 2 selector: console keys. The touch menu replaces this in phase 3.
    ESP_LOGI(TAG, "type a slot number in the monitor to boot it:");
    for (int i = 0; i < count; i++) {
        ESP_LOGI(TAG, "  [%u] %s %s", guests[i].ota_slot, guests[i].label, guests[i].version);
    }
    for (;;) {
        int c = getchar();
        if (c == EOF) {
            clearerr(stdin); // console stdin is non-blocking: EOF just means "no key yet"
        }
        if (c >= '0' && c <= '9') {
            int slot = c - '0';
            for (int i = 0; i < count; i++) {
                if (guests[i].ota_slot == slot) {
                    launcher_core_boot_guest((uint8_t)slot); // returns only on error
                }
            }
            ESP_LOGW(TAG, "no guest in ota_%d", slot);
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
