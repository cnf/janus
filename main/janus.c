#include <inttypes.h>
#include <stdio.h>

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

// Step 4.1 test console (the SD install screens replace this in 4.2):
//   ?       mount the card and list /janus/*.bin as a..p
//   <x><n>  install image x into slot n (e.g. "b1"), then press RESET
static launcher_image_t s_images[LAUNCHER_MAX_IMAGES];
static int s_count = -1;
static const char *s_root; // card mount point, set on the first list (card stays mounted)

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
    if (!s_root && board_sd_mount(&s_root) != ESP_OK) {
        s_root = NULL;
        ESP_LOGW(TAG, "no SD card");
        return;
    }
    char dir[32];
    snprintf(dir, sizeof(dir), "%s/%s", s_root, IMAGE_DIR);
    s_count = launcher_install_scan(dir, s_images, LAUNCHER_MAX_IMAGES);
    for (int i = 0; i < s_count; i++) {
        const launcher_image_t *m = &s_images[i];
        if (m->status == LAUNCHER_IMG_OK) {
            ESP_LOGI(TAG, "  [%c] %-24s '%s' %s . %s | IDF %s . %" PRIu32 " KB%s", 'a' + i, m->file, m->label,
                     m->version, m->date, m->idf_ver, m->image_len / 1024, m->merged ? " (merged)" : "");
        } else {
            ESP_LOGI(TAG, "  [-] %-24s %s", m->file, launcher_img_status_str(m->status));
        }
    }
    ESP_LOGI(TAG, "%d image(s); type <letter><slot> to install, e.g. a1", s_count < 0 ? 0 : s_count);
}

static void progress(uint32_t done, uint32_t total, void *ctx)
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
            if (launcher_install_write(&s_images[i], (uint8_t)(s - '0'), progress, NULL) == ESP_OK) {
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
        ESP_LOGI(TAG, "menu picked ota_%d", slot);
        launcher_core_boot_guest((uint8_t)slot); // returns only on error
        ESP_LOGE(TAG, "boot of ota_%d failed, back to the menu", slot);
    }
}
