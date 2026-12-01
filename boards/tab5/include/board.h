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

// LVGL is not thread safe: wrap every lv_* call. timeout_ms 0 = wait forever.
bool board_display_lock(uint32_t timeout_ms);
void board_display_unlock(void);

#ifdef __cplusplus
}
#endif
