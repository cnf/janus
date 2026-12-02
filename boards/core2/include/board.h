#pragma once

// Board layer seam: everything hardware-specific (display, touch, power) lives behind
// this header. Each boards/<BOARD> component provides it; the core never includes BSP headers.
// Display boards hand out an LVGL display; all lv_* calls must hold board_display_lock().

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

// Human-readable board name, for logs and the UI.
const char *board_name(void);

// Bring up display + touch (LVGL running, landscape, backlight on).
esp_err_t board_init(void);

// The LVGL display, valid after board_init().
lv_display_t *board_display(void);

// SD card, mounted only on request (never on a normal boot). Read-only use by the launcher.
// On success *mount_point is the VFS path of the card root.
esp_err_t board_sd_mount(const char **mount_point);
void board_sd_unmount(void);

// Buttons outside the display, numbered left to right from 0 (Core2: 3 touch zones under the
// screen; Tab5: none). The callback runs in the LVGL task with the display lock already held,
// once per press. NULL turns it off.
typedef void (*board_button_cb_t)(int button);
int board_button_count(void);
void board_set_button_cb(board_button_cb_t cb);

// LVGL is not thread safe: wrap every lv_* call. timeout_ms 0 = wait forever.
bool board_display_lock(uint32_t timeout_ms);
void board_display_unlock(void);

#ifdef __cplusplus
}
#endif
