#include "launcher_core.h"

#include <inttypes.h>
#include <string.h>

#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "boot_history";

#define HISTORY_LEN 16

// One boot. rom = the reason the ROM/bootloader sees (what the Janus bootloader decides on);
// idf = esp_reset_reason(), which adds IDF's own hints (e.g. brownout, panic) on top of it.
typedef struct {
    uint32_t seq;
    uint8_t rom;
    uint8_t idf;
} entry_t;

typedef struct {
    uint32_t next_seq;
    entry_t entries[HISTORY_LEN]; // ring, index = seq % HISTORY_LEN
} history_t;

static const char *idf_reason_name(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON:    return "POWERON";
    case ESP_RST_EXT:        return "EXT";
    case ESP_RST_SW:         return "SW";
    case ESP_RST_PANIC:      return "PANIC";
    case ESP_RST_INT_WDT:    return "INT_WDT";
    case ESP_RST_TASK_WDT:   return "TASK_WDT";
    case ESP_RST_WDT:        return "WDT";
    case ESP_RST_DEEPSLEEP:  return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:   return "BROWNOUT";
    case ESP_RST_SDIO:       return "SDIO";
    case ESP_RST_USB:        return "USB";
    case ESP_RST_JTAG:       return "JTAG";
    case ESP_RST_EFUSE:      return "EFUSE";
    case ESP_RST_PWR_GLITCH: return "PWR_GLITCH";
    case ESP_RST_CPU_LOCKUP: return "CPU_LOCKUP";
    default:                 return "UNKNOWN";
    }
}

void launcher_core_boot_history(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs init failed: %s", esp_err_to_name(err));
        return;
    }

    nvs_handle_t h;
    err = nvs_open("janus", NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs open failed: %s", esp_err_to_name(err));
        return;
    }

    history_t hist;
    size_t len = sizeof(hist);
    if (nvs_get_blob(h, "boot_hist", &hist, &len) != ESP_OK || len != sizeof(hist)) {
        memset(&hist, 0, sizeof(hist));
    }

    entry_t *e = &hist.entries[hist.next_seq % HISTORY_LEN];
    e->seq = hist.next_seq++;
    e->rom = (uint8_t)esp_rom_get_reset_reason(0);
    e->idf = (uint8_t)esp_reset_reason();

    err = nvs_set_blob(h, "boot_hist", &hist, sizeof(hist));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs write failed: %s", esp_err_to_name(err));
    }

    // Oldest first; the last line is this boot.
    uint32_t count = hist.next_seq < HISTORY_LEN ? hist.next_seq : HISTORY_LEN;
    ESP_LOGI(TAG, "last %" PRIu32 " boots (rom = what the Janus bootloader decides on):", count);
    for (uint32_t seq = hist.next_seq - count; seq < hist.next_seq; seq++) {
        const entry_t *x = &hist.entries[seq % HISTORY_LEN];
        ESP_LOGI(TAG, "  #%-4" PRIu32 " rom 0x%02x  idf %s", x->seq, x->rom,
                 idf_reason_name((esp_reset_reason_t)x->idf));
    }
}
