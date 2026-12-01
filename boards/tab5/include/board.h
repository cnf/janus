#pragma once

// Board layer seam: everything hardware-specific (display, touch, power) lives behind
// this header. Each boards/<BOARD> component provides it; the core never includes BSP headers.

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Human-readable board name, for logs and the UI.
const char *board_name(void);

// Bring up the board's hardware. Phase 0: nothing to bring up yet.
esp_err_t board_init(void);

#ifdef __cplusplus
}
#endif
