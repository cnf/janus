#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "esp_app_desc.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "launcher_core.h"
#include "launcher_install.h"
#include "ui.h"

static const char *TAG = "janus";

#define IMAGE_DIR "janus" // images live in /janus/ on the card

static launcher_image_t s_images[LAUNCHER_MAX_IMAGES]; // shared by the menu flow and the test console
static int s_count = -1;

// Mount the card (first use only) and check every /janus/*.bin. Returns the count, -1 = no card,
// -2 = no /janus/ folder.
static int scan_card(void)
{
    const char *root;
    if (board_sd_mount(&root) != ESP_OK) {
        return -1;
    }
    char dir[32];
    snprintf(dir, sizeof(dir), "%s/%s", root, IMAGE_DIR);
    s_count = launcher_install_scan(dir, s_images, LAUNCHER_MAX_IMAGES);
    return s_count < 0 ? -2 : s_count;
}

// ---- touch flow: Install from SD -------------------------------------------------------------

static void progress_ui(uint32_t done, uint32_t total, void *ctx)
{
    (void)ctx;
    ui_progress_set(done, total);
}

// Returns only when the user backs out to the menu (install screens end in ui_result, never return).
static void install_flow(launcher_guest_t *guests, int count)
{
    ui_message("Install from SD", "Reading the SD card...", false);
    int n = scan_card();
    if (n <= 0) {
        ui_message("Install from SD",
                   n == -1   ? "No SD card found.\nInsert a card and tap Back."
                   : n == -2 ? "No /" IMAGE_DIR "/ folder on the card.\nPut app images (.bin) in /" IMAGE_DIR "/."
                             : "No .bin images in /" IMAGE_DIR "/.",
                   true);
        return;
    }

    for (;;) {
        int slot = ui_pick_slot(guests, count);
        if (slot == UI_BACK) {
            return;
        }
        launcher_guest_t *g = NULL;
        for (int i = 0; i < count; i++) {
            if (guests[i].ota_slot == slot) {
                g = &guests[i];
            }
        }
        if (!g) {
            continue;
        }

        bool same[LAUNCHER_MAX_IMAGES] = {0};
        if (g->present) {
            ui_message("Install from SD", "Comparing with the installed app...", false);
            for (int i = 0; i < n; i++) {
                same[i] = launcher_install_same(&s_images[i], g->ota_slot);
            }
        }

        for (;;) {
            int pick = ui_pick_image(g, s_images, same, n, IMAGE_DIR);
            if (pick == UI_BACK) {
                break; // back to the slot picker
            }
            launcher_image_t *img = &s_images[pick];
            if (!ui_confirm(g, img)) {
                continue; // back to the image list
            }

            ESP_LOGI(TAG, "installing %s into ota_%u", img->file, g->ota_slot);
            ui_progress(g, img);
            esp_err_t err = launcher_install_write(img, g->ota_slot, progress_ui, NULL);
            board_sd_unmount();
            if (err == ESP_OK) {
                ui_result(true, g, img, false, NULL);
            }
            // Read the slot back instead of guessing from the error code: a failure before the erase
            // leaves the old app, anything later leaves the slot without a header (empty).
            launcher_guest_t now[LAUNCHER_MAX_GUESTS];
            int c = launcher_core_scan_guests(now, LAUNCHER_MAX_GUESTS);
            bool untouched = false;
            for (int i = 0; i < c; i++) {
                if (now[i].ota_slot == g->ota_slot) {
                    untouched = now[i].present;
                }
            }
            char detail[96];
            snprintf(detail, sizeof(detail), "Error: %s", esp_err_to_name(err));
            ui_result(false, g, img, !untouched, detail);
        }
    }
}

// ---- serial test console (step 4.1) ----------------------------------------------------------
//   ?       list /janus/*.bin as a..p
//   <x><n>  install image x into slot n (e.g. "b1"), then press RESET

static int key(void)
{
    for (;;) {
        int c = getchar();
        if (c != EOF) {
            return c;
        }
        clearerr(stdin); // console stdin is non-blocking: EOF just means "no key yet"
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

static void list_images(void)
{
    int n = scan_card();
    if (n == -1) {
        ESP_LOGW(TAG, "no SD card");
        return;
    }
    for (int i = 0; i < n; i++) {
        const launcher_image_t *m = &s_images[i];
        if (m->status == LAUNCHER_IMG_OK) {
            ESP_LOGI(TAG, "  [%c] %-24s '%s' %s . %s | IDF %s . %" PRIu32 " KB%s", 'a' + i, m->file, m->label,
                     m->version, m->date, m->idf_ver, m->image_len / 1024, m->merged ? " (merged)" : "");
        } else {
            ESP_LOGI(TAG, "  [-] %-24s %s", m->file, launcher_img_status_str(m->status));
        }
    }
    ESP_LOGI(TAG, "%d image(s); type <letter><slot> to install, e.g. a1", n < 0 ? 0 : n);
}

static void progress_log(uint32_t done, uint32_t total, void *ctx)
{
    (void)ctx;
    static uint32_t last;
    if (done == total || done - last >= 512 * 1024 || done < last) {
        ESP_LOGI(TAG, "  %" PRIu32 " / %" PRIu32 " KB", done / 1024, total / 1024);
        last = done;
    }
}

static void console_task(void *arg)
{
    ESP_LOGI(TAG, "console: '?' = list SD images, <letter><slot> = install");
    for (;;) {
        int c = key();
        if (c == '?') {
            list_images();
        } else if (c >= 'a' && c < 'a' + LAUNCHER_MAX_IMAGES) {
            int i = c - 'a';
            if (i >= s_count || s_images[i].status != LAUNCHER_IMG_OK) {
                ESP_LOGW(TAG, "no installable image [%c] (press ? first)", c);
                continue;
            }
            int s = key();
            if (s < '0' || s > '9') {
                ESP_LOGW(TAG, "slot must be a digit");
                continue;
            }
            ESP_LOGI(TAG, "installing %s into slot %c (ota_%c)", s_images[i].file, s, s);
            if (launcher_install_write(&s_images[i], (uint8_t)(s - '0'), progress_log, NULL) == ESP_OK) {
                ESP_LOGI(TAG, "done; press RESET to see it in the menu");
            }
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "Janus launcher on %s", board_name());
    ESP_ERROR_CHECK(board_init());
    launcher_core_log_running();
    launcher_core_boot_history();

    launcher_guest_t guests[LAUNCHER_MAX_GUESTS];
    int count = launcher_core_scan_guests(guests, LAUNCHER_MAX_GUESTS);
    int selected = launcher_core_selected_slot();

    char footer[48];
    snprintf(footer, sizeof(footer), "Janus %s", esp_app_get_description()->version);

    xTaskCreate(console_task, "console", 8192, NULL, 2, NULL);

    for (;;) {
        int slot = ui_run_menu(guests, count, selected, footer);
        if (slot == UI_MENU_INSTALL) {
            install_flow(guests, count);
            continue;
        }
        ESP_LOGI(TAG, "menu picked ota_%d", slot);
        launcher_core_boot_guest((uint8_t)slot); // returns only on error
        ESP_LOGE(TAG, "boot of ota_%d failed, back to the menu", slot);
    }
}
