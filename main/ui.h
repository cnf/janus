#pragma once

// Launcher screens (LVGL). Board-independent: draws on board_display() under board_display_lock().

#include "launcher_core.h"

// Show the boot menu: one card per slot (empty slots greyed), `selected` = last booted slot or -1.
// Blocks until a guest is tapped and returns its ota slot. The caller boots it.
int ui_run_menu(const launcher_guest_t *guests, int count, int selected, const char *footer);
