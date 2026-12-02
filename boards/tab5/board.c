#include "board.h"

#include "bsp/m5stack_tab5.h"
#include "esp_attr.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_log.h"
#include "esp_memory_utils.h"
#include "src/display/lv_display_private.h" // lv_display_t.flushing, cleared from the IRAM callback

// Display keeps running during flash erase/write (SD install):
// CONFIG_LCD_DSI_ISR_CACHE_SAFE keeps the DSI refresh DMA restarting while the cache is off;
// without it the panel underruns and flashes blue. That option makes the DSI driver reject
// callbacks that aren't in IRAM, and esp_lvgl_port registers a flash-resident one (its
// registration then fails and LVGL waits forever for flush-ready). The linker wrap
// (boards/tab5/CMakeLists.txt) swaps it for flush_ready_iram below, same behaviour.
esp_err_t __real_esp_lcd_dpi_panel_register_event_callbacks(esp_lcd_panel_handle_t panel,
                                                            const esp_lcd_dpi_panel_event_callbacks_t *cbs,
                                                            void *user_ctx);

static IRAM_ATTR bool flush_ready_iram(esp_lcd_panel_handle_t panel, esp_lcd_dpi_panel_event_data_t *edata,
                                       void *user_ctx)
{
    ((lv_display_t *)user_ctx)->flushing = 0; // = lv_display_flush_ready(), which lives in flash
    return false;
}

esp_err_t __wrap_esp_lcd_dpi_panel_register_event_callbacks(esp_lcd_panel_handle_t panel,
                                                            const esp_lcd_dpi_panel_event_callbacks_t *cbs,
                                                            void *user_ctx)
{
    esp_lcd_dpi_panel_event_callbacks_t mine = *cbs;
    if (mine.on_color_trans_done) {
        mine.on_color_trans_done = flush_ready_iram; // the only one esp_lvgl_port sets (avoid_tearing off)
    }
    if (mine.on_frame_buf_complete || mine.on_vsync) {
        ESP_LOGE("board", "unexpected DSI callback (avoid_tearing on?); not IRAM-safe");
    }
    if (!esp_ptr_internal(user_ctx)) {
        ESP_LOGE("board", "LVGL display object in PSRAM; DSI driver will refuse the callback");
    }
    esp_err_t err = __real_esp_lcd_dpi_panel_register_event_callbacks(panel, &mine, user_ctx);
    if (err != ESP_OK) {
        ESP_LOGE("board", "DSI callback registration failed: %s", esp_err_to_name(err));
    }
    return err;
}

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
    // Panel is 720x1280 portrait; the launcher is landscape.
    if (board_display_lock(0)) {
        bsp_display_rotate(s_disp, LV_DISPLAY_ROTATION_90);
        board_display_unlock();
    }
    return bsp_display_backlight_on();
}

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
        bsp_sdcard_unmount(); // release the LDO / host on a half-done mount
        return err;
    }
    s_sd_mounted = true;
    *mount_point = BSP_SD_MOUNT_POINT;
    return ESP_OK;
}

void board_sd_unmount(void)
{
    if (s_sd_mounted) {
        bsp_sdcard_unmount();
        s_sd_mounted = false;
    }
}

int board_button_count(void)
{
    return 0;
}

void board_set_button_cb(board_button_cb_t cb)
{
    (void)cb;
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
