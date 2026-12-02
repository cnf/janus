#pragma once

// Portable launcher core: no board or display code here.

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LAUNCHER_MAX_GUESTS 16
#define LAUNCHER_LABEL_LEN 32

typedef struct {
    uint8_t ota_slot;                // boots as ota_<ota_slot>
    bool present;                    // false = empty slot (rest of the fields are zero)
    char label[LAUNCHER_LABEL_LEN];  // image project_name
    char version[32];                // image version
    char idf_ver[32];                // IDF the image was built with
    char date[16];                   // compile date as IDF stores it ("Dec  1 2026")
    uint32_t image_size;             // bytes used by the image (0 if unknown)
    uint32_t slot_size;              // partition size
} launcher_guest_t;

// Log which partition and image (project_name, version) is running.
void launcher_core_log_running(void);

// Test aid: record this boot's reset reason in NVS and print the last few boots, oldest first.
// Lets resets done on battery (no console) be read back on the next boot with USB attached.
void launcher_core_boot_history(void);

// List every ota slot in the partition table, installed or empty. Fills up to `max` entries,
// returns the count. Checks the image's app description only; the bootloader fully verifies
// before booting and falls back to the launcher on a bad image.
int launcher_core_scan_guests(launcher_guest_t *out, int max);

// The ota slot stored in janus_boot (= last booted guest), or -1 if none/invalid.
int launcher_core_selected_slot(void);

// Store `ota_slot` in janus_boot (skips the flash write if unchanged), then restart.
// The bootloader boots that slot on the software reset. Returns only on error.
esp_err_t launcher_core_boot_guest(uint8_t ota_slot);

#ifdef __cplusplus
}
#endif
