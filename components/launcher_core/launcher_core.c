#include "launcher_core.h"

#include <inttypes.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"

static const char *TAG = "launcher_core";

void launcher_core_log_running(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_app_desc_t *desc = esp_app_get_description();

    if (running) {
        ESP_LOGI(TAG, "running '%s' %s from partition '%s' @0x%" PRIx32 " (%" PRIu32 " KB)",
                 desc->project_name, desc->version, running->label, running->address,
                 running->size / 1024);
    } else {
        ESP_LOGW(TAG, "running '%s' %s, partition unknown", desc->project_name, desc->version);
    }
}
