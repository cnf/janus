#include "board.h"

#include "bsp/m5stack_core_2.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "src/indev/lv_indev_private.h" // lv_indev_t.read_cb: wrapped below

static const char *TAG = "board";
static lv_display_t *s_disp;

// The three "buttons" (circles under the screen) are no hardware of their own: the FT6336 panel
// runs past the 240 visible rows (measured: presses land at y 267-279). The BSP passes those
// points to LVGL unfiltered, so the read callback is wrapped: points below the screen become
// button presses and never reach LVGL. Zones as M5's Core2 library (x 10-120 / 130-200 / 230-310);
// measured centres A ~85, B ~180, C ~285.
static lv_indev_read_cb_t s_touch_read;
static board_button_cb_t s_button_cb;

static int button_at(int32_t x)
{
    return x >= 10 && x < 120 ? 0 : x >= 130 && x < 200 ? 1 : x >= 230 && x < 310 ? 2 : -1;
}

static void touch_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    static bool s_down; // log once per press
    s_touch_read(indev, data);
    if (data->state == LV_INDEV_STATE_PRESSED && data->point.y >= BSP_LCD_V_RES) {
        if (!s_down) {
            int b = button_at(data->point.x);
            ESP_LOGD(TAG, "below screen: x %d y %d -> button %d", (int)data->point.x, (int)data->point.y, b);
            if (b >= 0 && s_button_cb) {
                s_button_cb(b); // LVGL task, lock held
            }
        }
        s_down = true;
        data->state = LV_INDEV_STATE_RELEASED; // not a tap on the bottom row of the screen
    } else if (data->state == LV_INDEV_STATE_RELEASED) {
        s_down = false;
    }
}

const char *board_name(void)
{
    return "M5Stack Core2";
}

esp_err_t board_init(void)
{
    s_disp = bsp_display_start(); // LVGL task + ILI9341 (SPI) + FT6336 touch; panel is native 320x240 landscape
    if (!s_disp) {
        ESP_LOGE(TAG, "display start failed");
        return ESP_FAIL;
    }
    lv_indev_t *touch = bsp_display_get_input_dev();
    if (touch && board_display_lock(0)) {
        s_touch_read = touch->read_cb;
        lv_indev_set_read_cb(touch, touch_read);
        board_display_unlock();
    }
    return bsp_display_backlight_on();
}

// SD shares SPI2 with the LCD (separate CS). The BSP's README says they don't work together; the
// concrete problem in its code is bsp_sdcard_unmount(), which spi_bus_free()s the bus the LCD is
// still on. So: mount through the BSP (the bus is already up from the LCD, its init is skipped)
// and unmount the FAT/card ourselves, leaving the bus alone. The SDSPI driver acquires the bus
// per command, so LCD flushes wait in between instead of colliding.
static bool s_sd_mounted;

esp_err_t board_sd_mount(const char **mount_point)
{
    if (s_sd_mounted) { // menu and test console share one mount
        *mount_point = BSP_SD_MOUNT_POINT;
        return ESP_OK;
    }
    esp_err_t err = bsp_sdcard_mount(); // never formats: CONFIG_BSP_SD_FORMAT_ON_MOUNT_FAIL is off
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD mount failed: %s", esp_err_to_name(err));
        return err;
    }
    sdmmc_card_t *card = bsp_sdcard_get_handle();
    ESP_LOGI(TAG, "SD mounted: %s, %llu MB", card->cid.name,
             (unsigned long long)card->csd.capacity * card->csd.sector_size / (1024 * 1024));
    s_sd_mounted = true;
    *mount_point = BSP_SD_MOUNT_POINT;
    return ESP_OK;
}

void board_sd_unmount(void)
{
    if (s_sd_mounted) {
        esp_vfs_fat_sdcard_unmount(BSP_SD_MOUNT_POINT, bsp_sdcard_get_handle()); // NOT bsp_sdcard_unmount
        s_sd_mounted = false;
    }
}

int board_button_count(void)
{
    return 3;
}

void board_set_button_cb(board_button_cb_t cb)
{
    if (board_display_lock(0)) { // the callback is read in the LVGL task
        s_button_cb = cb;
        board_display_unlock();
    }
}

lv_display_t *board_display(void)
{
    return s_disp;
}

bool board_display_lock(uint32_t timeout_ms)
{
    return bsp_display_lock(timeout_ms);
}

void board_display_unlock(void)
{
    bsp_display_unlock();
}
