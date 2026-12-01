// Janus test guest: says where it runs and why it booted, then waits for a console key:
//   r = esp_restart()  (expect: stays in this guest)
//   p = abort()/panic  (expect: stays in this guest)
// RESET button / power cycle should land back in the Janus launcher.
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "guest";

void app_main(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    ESP_LOGI(TAG, "'%s' running from '%s' @0x%" PRIx32 ", rom reset reason 0x%02x",
             esp_app_get_description()->project_name, running ? running->label : "?",
             running ? running->address : 0, (unsigned)esp_rom_get_reset_reason(0));
    ESP_LOGI(TAG, "keys: r = esp_restart, p = panic");

    for (;;) {
        int c = getchar();
        if (c == EOF) {
            clearerr(stdin); // console stdin is non-blocking: EOF just means "no key yet"
        }
        if (c == 'r') {
            ESP_LOGI(TAG, "esp_restart()");
            esp_restart();
        } else if (c == 'p') {
            ESP_LOGI(TAG, "abort()");
            abort();
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
