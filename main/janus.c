#include "board.h"
#include "esp_err.h"
#include "esp_log.h"
#include "launcher_core.h"

static const char *TAG = "janus";

void app_main(void)
{
    ESP_LOGI(TAG, "Janus launcher on %s", board_name());
    ESP_ERROR_CHECK(board_init());
    launcher_core_log_running();
    launcher_core_boot_history();
}
