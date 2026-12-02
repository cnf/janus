#include "launcher_core.h"

#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "esp_system.h"
#if CONFIG_IDF_TARGET_ESP32
#include "esp_rom_serial_output.h"
#include "esp_rom_sys.h"
#endif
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
        launcher_guest_t *g = &out[count++];
        memset(g, 0, sizeof(*g));
        g->ota_slot = (uint8_t)slot;
        g->slot_size = p->size;

        esp_app_desc_t desc;
        if (esp_ota_get_partition_description(p, &desc) != ESP_OK) {
            ESP_LOGI(TAG, "ota_%d @0x%" PRIx32 ": empty", slot, p->address);
            continue;
        }
        g->present = true;
        snprintf(g->label, sizeof(g->label), "%s", desc.project_name);
        snprintf(g->version, sizeof(g->version), "%s", desc.version);
        snprintf(g->idf_ver, sizeof(g->idf_ver), "%s", desc.idf_ver);
        snprintf(g->date, sizeof(g->date), "%.*s", (int)sizeof(desc.date), desc.date);

        // Image length from the segment headers (no hash check; the bootloader verifies on boot).
        esp_partition_pos_t pos = {.offset = p->address, .size = p->size};
        esp_image_metadata_t meta;
        if (esp_image_get_metadata(&pos, &meta) == ESP_OK) {
            g->image_size = meta.image_len;
        }
        ESP_LOGI(TAG, "ota_%d @0x%" PRIx32 ": '%s' %s (IDF %s), %" PRIu32 " of %" PRIu32 " KB", slot,
                 p->address, g->label, g->version, g->idf_ver, g->image_size / 1024, g->slot_size / 1024);
    }
    return count;
}

static const esp_partition_t *policy_partition(void)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                    (esp_partition_subtype_t)JANUS_POLICY_SUBTYPE, NULL);
}

static void policy_record(janus_policy_t *rec, uint8_t ota_slot)
{
    memset(rec, 0xFF, sizeof(*rec));
    rec->magic = JANUS_POLICY_MAGIC;
    rec->version = JANUS_POLICY_VERSION;
    rec->ota_slot = ota_slot;
    rec->crc = esp_rom_crc32_le(0, (const uint8_t *)rec, offsetof(janus_policy_t, crc));
}

int launcher_core_selected_slot(void)
{
    const esp_partition_t *p = policy_partition();
    janus_policy_t have, want;
    if (!p || esp_partition_read(p, 0, &have, sizeof(have)) != ESP_OK) {
        return -1;
    }
    policy_record(&want, have.ota_slot); // same checks as the bootloader: magic, version, CRC
    return memcmp(&have, &want, sizeof(want)) == 0 ? have.ota_slot : -1;
}

esp_err_t launcher_core_boot_guest(uint8_t ota_slot)
{
    const esp_partition_t *p = policy_partition();
    if (!p) {
        ESP_LOGE(TAG, "no janus_boot partition (data subtype 0x%02x)", JANUS_POLICY_SUBTYPE);
        return ESP_ERR_NOT_FOUND;
    }

    janus_policy_t want;
    policy_record(&want, ota_slot);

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
#if CONFIG_IDF_TARGET_ESP32
    // ESP32: esp_restart() is a CPU reset (0x0c); the guest inherits peripheral/pin state the
    // launcher left behind (GPIO matrix, IO_MUX, LCD/SD bus). Seen on the Core2: CircuitPython's
    // LCD writes have no effect after the launcher, but work from a cold boot. A digital-system
    // reset (0x03, CORE_SW; the bootloader also keeps the guest on it) clears that like a power-on.
    fflush(stdout);
    esp_rom_output_tx_wait_idle(CONFIG_ESP_CONSOLE_ROM_SERIAL_PORT_NUM);
    esp_rom_software_reset_system();
#endif
    esp_restart();
}
