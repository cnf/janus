#include "ui.h"

#include <inttypes.h>
#include <stdio.h>

#include "board.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

// Boot menu, as docs/mockups/menu.html. Landscape 1280x720, one card per ota slot, no scrolling.
// Square, opaque fills only (fast path on the P4 PPA).

#define COL_BG        0x101418
#define COL_HEADER    0x1a2028
#define COL_CARD      0x1e2630
#define COL_EMPTY     0x151a20
#define COL_TEXT      0xffffff
#define COL_DIM       0x8a97a6
#define COL_DIMMER    0x56616e
#define COL_FOOTER    0x6b7785
#define COL_ACTION    0x0098ff // owner: Boot bar
#define COL_STATE     0xff6700 // owner: last booted

#if LVGL_VERSION_MAJOR == 9 && LVGL_VERSION_MINOR < 3 // enum renamed in LVGL 9.3
#define LV_LABEL_LONG_MODE_DOTS LV_LABEL_LONG_DOT
#endif

static QueueHandle_t s_pick;

static lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    return l;
}

static lv_obj_t *plain_box(lv_obj_t *parent, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void on_card(lv_event_t *e)
{
    lv_obj_t *card = lv_event_get_current_target(e);
    lv_obj_t *bar = lv_obj_get_user_data(card);
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    if (bar) {
        lv_label_set_text(lv_obj_get_child(bar, 0), "Booting...");
    }
    xQueueSend(s_pick, &slot, 0);
}

static void size_text(char *buf, size_t len, uint32_t used, uint32_t total)
{
    uint32_t mb = 1024 * 1024;
    snprintf(buf, len, "%" PRIu32 ".%" PRIu32 " MB of %" PRIu32 " MB", used / mb, (used % mb) * 10 / mb,
             total / mb);
}

static void card(lv_obj_t *row, const launcher_guest_t *g, bool last)
{
    lv_obj_t *c = plain_box(row, g->present ? COL_CARD : COL_EMPTY);
    lv_obj_set_flex_grow(c, 1);
    lv_obj_set_height(c, LV_PCT(100));
    lv_obj_set_style_pad_all(c, 36, 0);
    lv_obj_set_style_border_width(c, 4, 0);
    lv_obj_set_style_border_color(c, lv_color_hex(last ? COL_STATE : (g->present ? COL_CARD : COL_EMPTY)), 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);

    // Top line: slot name, "last booted" tag on the right.
    lv_obj_t *top = plain_box(c, g->present ? COL_CARD : COL_EMPTY);
    lv_obj_set_size(top, LV_PCT(100), LV_SIZE_CONTENT);
    char slot[16];
    snprintf(slot, sizeof(slot), "Slot %u", g->ota_slot);
    lv_obj_align(label(top, slot, &lv_font_montserrat_24, COL_DIM), LV_ALIGN_LEFT_MID, 0, 0);
    if (last) {
        lv_obj_t *tag = plain_box(top, COL_STATE);
        lv_obj_set_size(tag, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_hor(tag, 12, 0);
        lv_obj_set_style_pad_ver(tag, 2, 0);
        label(tag, "last booted", &lv_font_montserrat_24, COL_TEXT);
        lv_obj_align(tag, LV_ALIGN_RIGHT_MID, 0, 0);
    }

    lv_obj_t *name = label(c, g->present ? g->label : "empty", &lv_font_montserrat_48,
                           g->present ? COL_TEXT : COL_DIMMER);
    lv_obj_set_width(name, LV_PCT(100));
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_margin_top(name, 40, 0);

    if (!g->present) {
        return; // not clickable, no Boot bar
    }

    char meta[96], size[40];
    size_text(size, sizeof(size), g->image_size, g->slot_size);
    snprintf(meta, sizeof(meta), "%s  -  IDF %s\n%s", g->version, g->idf_ver, size);
    lv_obj_t *m = label(c, meta, &lv_font_montserrat_24, COL_DIM);
    lv_obj_set_width(m, LV_PCT(100));
    lv_obj_set_style_margin_top(m, 16, 0);

    lv_obj_t *spacer = plain_box(c, COL_CARD);
    lv_obj_set_width(spacer, 1);
    lv_obj_set_flex_grow(spacer, 1);

    lv_obj_t *bar = plain_box(c, COL_ACTION);
    lv_obj_set_size(bar, LV_PCT(100), 96);
    lv_obj_center(label(bar, "Boot", &lv_font_montserrat_48, COL_TEXT));
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE); // the whole card is the target

    lv_obj_set_user_data(c, bar);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(c, on_card, LV_EVENT_CLICKED, (void *)(intptr_t)g->ota_slot);
}

int ui_run_menu(const launcher_guest_t *guests, int count, int selected, const char *footer)
{
    s_pick = xQueueCreate(1, sizeof(int));

    board_display_lock(0);
    lv_obj_t *scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *header = plain_box(scr, COL_HEADER);
    lv_obj_set_size(header, LV_PCT(100), 88);
    lv_obj_set_style_pad_hor(header, 40, 0);
    lv_obj_align(label(header, "Janus", &lv_font_montserrat_48, COL_TEXT), LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(label(header, board_name(), &lv_font_montserrat_24, COL_DIM), LV_ALIGN_RIGHT_MID, 0, 0);

    lv_obj_t *row = plain_box(scr, COL_BG);
    lv_obj_set_size(row, LV_PCT(100), 440 + 48);
    lv_obj_align(row, LV_ALIGN_TOP_LEFT, 0, 88);
    lv_obj_set_style_pad_top(row, 48, 0);
    lv_obj_set_style_pad_hor(row, 40, 0);
    lv_obj_set_style_pad_column(row, 40, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    for (int i = 0; i < count; i++) {
        card(row, &guests[i], guests[i].present && guests[i].ota_slot == selected);
    }
    if (count == 0) {
        lv_obj_center(label(row, "No guest slots in the partition table", &lv_font_montserrat_24, COL_DIM));
    }

    lv_obj_t *foot = plain_box(scr, COL_BG);
    lv_obj_set_size(foot, LV_PCT(100), 64);
    lv_obj_set_style_pad_hor(foot, 40, 0);
    lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_align(label(foot, "RESET returns here", &lv_font_montserrat_24, COL_FOOTER), LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(label(foot, footer, &lv_font_montserrat_24, COL_FOOTER), LV_ALIGN_RIGHT_MID, 0, 0);
    board_display_unlock();

    int slot;
    xQueueReceive(s_pick, &slot, portMAX_DELAY);
    vTaskDelay(pdMS_TO_TICKS(100)); // let "Booting..." reach the panel
    return slot;
}
