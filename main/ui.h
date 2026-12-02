#pragma once

// Launcher screens (LVGL). Board-independent: draws on board_display() under board_display_lock().
// Every screen blocks the calling task (app_main) until the user taps; taps come in from the LVGL task.

#include <stdbool.h>
#include <stdint.h>

#include "launcher_core.h"
#include "launcher_install.h"

#define UI_MENU_INSTALL (-1) // ui_run_menu: "Install from SD" tapped
#define UI_BACK         (-1) // pickers: Back tapped

// Boot menu: one card per slot (empty slots greyed), `selected` = last booted slot or -1.
// Returns the tapped guest's ota slot (the caller boots it) or UI_MENU_INSTALL.
int ui_run_menu(const launcher_guest_t *guests, int count, int selected, const char *footer);

// Plain message. With `back` the screen has a Back button and this blocks until it is tapped;
// without, it returns at once (busy screen, e.g. while reading the card).
void ui_message(const char *title, const char *text, bool back);

// Install, step 1: pick the slot to write. Returns the ota slot or UI_BACK.
int ui_pick_slot(const launcher_guest_t *guests, int count);

// Step 2: pick the image for `slot`. same[i] = image i is already in the slot. Returns index or UI_BACK.
int ui_pick_image(const launcher_guest_t *slot, const launcher_image_t *imgs, const bool *same, int n,
                  const char *dir_name);

// Step 3: old -> new, Cancel / Install. True = install.
bool ui_confirm(const launcher_guest_t *slot, const launcher_image_t *img);

// Step 4: progress screen (no input), then updates from the installing task.
void ui_progress(const launcher_guest_t *slot, const launcher_image_t *img);
void ui_progress_set(uint32_t done, uint32_t total);

// Step 5: done / failed. No input: the owner presses RESET. Never returns.
void ui_result(bool ok, const launcher_guest_t *slot, const launcher_image_t *img, bool slot_empty,
               const char *detail);
