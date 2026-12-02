/*
 * Janus second-stage bootloader.
 *
 * Based on ESP-IDF's stock bootloader_start.c and examples/custom_bootloader/bootloader_multiboot.
 * Picks the image by reset reason + the janus_boot record (janus_policy.h), never by otadata:
 *   - guest software reset (esp_restart / panic / RTC-WDT restart) or deep-sleep wake
 *     -> the ota slot in janus_boot
 *   - every other reset (RESET button, power, watchdog, USB/JTAG) -> factory (the Janus launcher)
 *   - anything missing or invalid     -> factory
 * The bootloader never writes flash.
 */
#include <stdbool.h>
#include <stddef.h>
#include <sys/reent.h>
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_rom_crc.h"
#include "bootloader_init.h"
#include "bootloader_utility.h"
#include "bootloader_common.h"
#include "bootloader_flash_priv.h"
#include "esp_flash_partitions.h"
#include "esp_image_format.h"
#include "soc/reset_reasons.h"
#include "janus_policy.h"

static const char *TAG = "janus";

static int janus_select(const bootloader_state_t *bs);

void __attribute__((noreturn)) call_start_cpu0(void)
{
    // 1. Hardware initialization
    if (bootloader_init() != ESP_OK) {
        bootloader_reset();
    }

    // 2. Load partition table
    bootloader_state_t bs = {0};
    if (!bootloader_utility_load_partition_table(&bs)) {
        ESP_LOGE(TAG, "load partition table error!");
        bootloader_reset();
    }

    // 3. Pick and boot. load_boot_image falls back to factory if the pick fails to load.
    bootloader_utility_load_boot_image(&bs, janus_select(&bs));
}

// Resets after which the selected guest keeps running: the guest restarted itself in software.
// Everything else returns to the launcher. Measured on the Tab5: RESET button, power-off/on and
// even a battery pull all report HP_SYS_HP_WDT_RESET (0x07), and a host flash/monitor reports
// USB_UART (0x17) -> watchdog resets can't be told apart from a physical reset, so they go to
// the launcher too (a hung guest lands in the launcher; safe failure).
// Exception: CORE_RWDT (0x09). OrcSDR restarts itself through the RTC watchdog (its issue #127, SD
// wedge after esp_restart) - also once right after we boot it with a software reset. Measured on the
// Tab5: that reports 0x09, the RESET button never does. Cost: a guest that hangs before the
// bootloader's RTC watchdog is disabled reboots into itself until RESET.
static bool reset_keeps_guest(soc_reset_reason_t reason)
{
    switch (reason) {
    case RESET_REASON_CORE_SW:          // esp_restart()
    case RESET_REASON_CPU0_SW:          // panic reboot (the name every target has)
#if CONFIG_IDF_TARGET_ESP32
    case RESET_REASON_CORE_RTC_WDT:     // ESP32 name of the RTC watchdog core reset (0x09)
#else
    case RESET_REASON_CORE_RWDT:        // guest-triggered RTC watchdog reset (OrcSDR clean restart)
#endif
    case RESET_REASON_CORE_DEEP_SLEEP:  // wake from deep sleep
        return true;
    default:
        return false;
    }
}

// Find the janus_boot partition by subtype. Returns false if the table has none.
static bool find_policy_partition(esp_partition_pos_t *out)
{
    for (int i = 0; i < ESP_PARTITION_TABLE_MAX_ENTRIES; i++) {
        esp_partition_info_t entry;
        if (bootloader_flash_read(ESP_PARTITION_TABLE_OFFSET + i * sizeof(entry), &entry,
                                  sizeof(entry), false) != ESP_OK) {
            return false;
        }
        if (entry.magic != ESP_PARTITION_MAGIC) {
            return false; // end of table (or MD5 entry)
        }
        if (entry.type == PART_TYPE_DATA && entry.subtype == JANUS_POLICY_SUBTYPE) {
            *out = entry.pos;
            return true;
        }
    }
    return false;
}

static bool read_policy(janus_policy_t *policy)
{
    esp_partition_pos_t pos;
    if (!find_policy_partition(&pos)) {
        ESP_LOGW(TAG, "no janus_boot partition (subtype 0x%02x)", JANUS_POLICY_SUBTYPE);
        return false;
    }
    if (bootloader_flash_read(pos.offset, policy, sizeof(*policy), false) != ESP_OK) {
        ESP_LOGW(TAG, "janus_boot read failed");
        return false;
    }
    if (policy->magic != JANUS_POLICY_MAGIC || policy->version != JANUS_POLICY_VERSION) {
        ESP_LOGI(TAG, "no selection stored");
        return false;
    }
    uint32_t crc = esp_rom_crc32_le(0, (const uint8_t *)policy, offsetof(janus_policy_t, crc));
    if (crc != policy->crc) {
        ESP_LOGW(TAG, "janus_boot CRC mismatch");
        return false;
    }
    return true;
}

static int janus_select(const bootloader_state_t *bs)
{
    soc_reset_reason_t reason = esp_rom_get_reset_reason(0);
    bool keep = reset_keeps_guest(reason);
    ESP_LOGI(TAG, "reset reason 0x%02x -> %s", (unsigned)reason,
             keep ? "stored selection" : "launcher");
    if (!keep) {
        return FACTORY_INDEX;
    }

    janus_policy_t policy;
    if (!read_policy(&policy)) {
        return FACTORY_INDEX;
    }

    int slot = policy.ota_slot;
    if (slot >= (int)bs->app_count || bs->ota[slot].size == 0) {
        ESP_LOGW(TAG, "selected ota_%d not in partition table", slot);
        return FACTORY_INDEX;
    }

    // Verify here: on a bad image load_boot_image would walk down to the NEXT LOWER ota slot
    // (another guest) before factory. A bad pick must land in the launcher instead.
    esp_image_metadata_t md = {0};
    if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &bs->ota[slot], &md) != ESP_OK) {
        ESP_LOGW(TAG, "selected ota_%d holds no valid image", slot);
        return FACTORY_INDEX;
    }

    ESP_LOGI(TAG, "booting ota_%d", slot);
    return slot;
}

#if CONFIG_LIBC_NEWLIB
// Return global reent struct if any newlib functions are linked to bootloader
struct _reent *__getreent(void)
{
    return _GLOBAL_REENT;
}
#endif
