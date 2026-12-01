#include "launcher_core.h"

#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "esp_system.h"
#include "janus_policy.h"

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

int launcher_core_scan_guests(launcher_guest_t *out, int max)
{
    int count = 0;
    for (int slot = 0; slot < LAUNCHER_MAX_GUESTS && count < max; slot++) {
        const esp_partition_t *p = esp_partition_find_first(
            ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_OTA(slot), NULL);
        if (!p) {
            continue;
        }
        esp_app_desc_t desc;
        if (esp_ota_get_partition_description(p, &desc) != ESP_OK) {
            ESP_LOGI(TAG, "ota_%d @0x%" PRIx32 ": empty", slot, p->address);
            continue;
        }
        launcher_guest_t *g = &out[count++];
        g->ota_slot = (uint8_t)slot;
        snprintf(g->label, sizeof(g->label), "%s", desc.project_name);
        snprintf(g->version, sizeof(g->version), "%s", desc.version);
        ESP_LOGI(TAG, "ota_%d @0x%" PRIx32 ": '%s' %s (IDF %s)", slot, p->address, desc.project_name,
                 desc.version, desc.idf_ver);
    }
    return count;
}

static const esp_partition_t *policy_partition(void)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                    (esp_partition_subtype_t)JANUS_POLICY_SUBTYPE, NULL);
}

esp_err_t launcher_core_boot_guest(uint8_t ota_slot)
{
    const esp_partition_t *p = policy_partition();
    if (!p) {
        ESP_LOGE(TAG, "no janus_boot partition (data subtype 0x%02x)", JANUS_POLICY_SUBTYPE);
        return ESP_ERR_NOT_FOUND;
    }

    janus_policy_t want;
    memset(&want, 0xFF, sizeof(want));
    want.magic = JANUS_POLICY_MAGIC;
    want.version = JANUS_POLICY_VERSION;
    want.ota_slot = ota_slot;
    want.crc = esp_rom_crc32_le(0, (const uint8_t *)&want, offsetof(janus_policy_t, crc));

    janus_policy_t have;
    esp_err_t err = esp_partition_read(p, 0, &have, sizeof(have));
    if (err == ESP_OK && memcmp(&have, &want, sizeof(want)) == 0) {
        ESP_LOGI(TAG, "janus_boot already selects ota_%u, no write", ota_slot);
    } else {
        err = esp_partition_erase_range(p, 0, p->erase_size);
        if (err == ESP_OK) {
            err = esp_partition_write(p, 0, &want, sizeof(want));
        }
        if (err == ESP_OK) {
            err = esp_partition_read(p, 0, &have, sizeof(have));
        }
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "janus_boot write failed: %s", esp_err_to_name(err));
            return err;
        }
        if (memcmp(&have, &want, sizeof(want)) != 0) {
            ESP_LOGE(TAG, "janus_boot read-back mismatch");
            return ESP_ERR_INVALID_CRC;
        }
        ESP_LOGI(TAG, "janus_boot now selects ota_%u", ota_slot);
    }

    ESP_LOGI(TAG, "restarting into ota_%u", ota_slot);
    esp_restart();
}
