#include "board.h"

#include "bsp/m5stack_tab5.h"
#include "esp_log.h"

static const char *TAG = "board";
static lv_display_t *s_disp;

const char *board_name(void)
{
    return "M5Stack Tab5";
}

esp_err_t board_init(void)
{
    s_disp = bsp_display_start(); // LVGL task + MIPI panel + touch; BSP default = SW rotation enabled
    if (!s_disp) {
        ESP_LOGE(TAG, "display start failed");
        return ESP_FAIL;
    }
    // Panel is 720x1280 portrait; the launcher is landscape (same as the admin panel).
    if (board_display_lock(0)) {
        bsp_display_rotate(s_disp, LV_DISPLAY_ROTATION_90);
        board_display_unlock();
    }
    return bsp_display_backlight_on();
}

esp_err_t board_sd_mount(const char **mount_point)
{
    esp_err_t err = bsp_sdcard_mount(); // never formats: CONFIG_BSP_SD_FORMAT_ON_MOUNT_FAIL is off
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD mount failed: %s", esp_err_to_name(err));
        bsp_sdcard_unmount(); // release the LDO / host on a half-done mount
        return err;
    }
    *mount_point = BSP_SD_MOUNT_POINT;
    return ESP_OK;
}

void board_sd_unmount(void)
{
    bsp_sdcard_unmount();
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
