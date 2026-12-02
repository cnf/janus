#pragma once

// Install app images from a directory (the SD card) into ota slots. Portable: the caller mounts
// the card through the board layer and passes the directory. Files are only read; the only flash
// written is the chosen ota app partition (never bootloader, table, factory, nvs or janus_boot).

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LAUNCHER_MAX_IMAGES 16
#define LAUNCHER_PATH_LEN 160

typedef enum {
    LAUNCHER_IMG_OK = 0,
    LAUNCHER_IMG_NOT_APP,    // no app image (data file, bootloader, merged image without an app)
    LAUNCHER_IMG_WRONG_CHIP, // built for another chip (chip_id says which)
    LAUNCHER_IMG_CHIP_REV,   // this chip revision is outside the image's min/max
    LAUNCHER_IMG_CORRUPT,    // truncated, bad checksum or bad SHA-256
    LAUNCHER_IMG_READ_ERR,   // file could not be read
} launcher_img_status_t;

typedef struct {
    char path[LAUNCHER_PATH_LEN]; // full path on the card
    char file[64];                // file name only (display hint)
    launcher_img_status_t status;
    bool merged;                  // app taken from a merged (esptool merge-bin) image
    uint32_t offset;              // app image offset inside the file
    uint32_t image_len;           // bytes to write (incl. checksum padding + appended hash)
    uint16_t chip_id;             // esp_chip_id_t from the image header
    char label[32];               // esp_app_desc project_name
    char version[32];
    char idf_ver[32];
    char date[16];                // compile date as IDF stores it ("Dec  1 2026")
    char time[16];
    uint8_t sha256[32];           // SHA-256 of the image_len bytes (identity / read-back check)
} launcher_image_t;

const char *launcher_img_status_str(launcher_img_status_t s);

// Read and fully check one file (header, chip, segments, checksum, appended SHA-256).
// Fills `img` (status in img->status) and returns the status.
launcher_img_status_t launcher_install_check(const char *path, launcher_image_t *img);

// Check every *.bin in `dir`, sorted by file name. Returns the count, or -1 if `dir` can't be opened.
int launcher_install_scan(const char *dir, launcher_image_t *out, int max);

// True if ota_<ota_slot> holds exactly this image (same length, SHA-256 of the slot's bytes).
// Reads up to image_len bytes of flash, only when the lengths match.
bool launcher_install_same(const launcher_image_t *img, uint8_t ota_slot);

// Human-readable chip name for an esp_chip_id_t value ("ESP32-S3"), "chip 0x.." if unknown.
const char *launcher_chip_name(uint16_t chip_id);

// `done` of `total` bytes written. Called from the installing task.
typedef void (*launcher_progress_cb_t)(uint32_t done, uint32_t total, void *ctx);

// Progress: called once with done = 0 before the erase (can take seconds), then per chunk.
// Install a checked image into ota_<ota_slot>. Re-checks the file first (card may have changed),
// erases, writes everything except the first 4 KB, then the first 4 KB (header) last, then
// verifies the slot (SHA-256 read-back + esp_image_verify). On failure after the erase the slot
// is left without a header, i.e. empty for the menu and never booted.
esp_err_t launcher_install_write(const launcher_image_t *img, uint8_t ota_slot,
                                 launcher_progress_cb_t cb, void *ctx);

#ifdef __cplusplus
}
#endif
