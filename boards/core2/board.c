#include "board.h"

#include "bsp/m5stack_core_2.h"
#include "esp_log.h"

static const char *TAG = "board";
static lv_display_t *s_disp;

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
    return bsp_display_backlight_on();
}

// SD shares SPI2 with the LCD and the BSP warns they don't work together (its unmount frees the
// bus under the LCD). Off until the SD phase has tested that; the UI shows "no card".
esp_err_t board_sd_mount(const char **mount_point)
{
    (void)mount_point;
    ESP_LOGW(TAG, "SD not supported on this board yet");
    return ESP_ERR_NOT_SUPPORTED;
}

void board_sd_unmount(void)
{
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
