#include "ui.h"

#include <stdio.h>

#include "board.h"

// Phase 3 step 1: placeholder screen proving display + touch. The menu replaces it in step 2.
// Colours (owner): 0x0098ff = action, 0xff6700 = state.

static lv_obj_t *s_count;
static unsigned s_taps;

static void on_tap(lv_event_t *e)
{
    (void)e;
    char buf[32];
    snprintf(buf, sizeof(buf), "taps: %u", ++s_taps);
    lv_label_set_text(s_count, buf);
}

void ui_show_placeholder(void)
{
    if (!board_display_lock(0)) {
        return;
    }
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x101418), 0);

    lv_obj_t *title = lv_label_create(scr);
    lv_label_set_text(title, "Janus");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xffffff), 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 40, 24);

    lv_obj_t *board = lv_label_create(scr);
    lv_label_set_text(board, board_name());
    lv_obj_set_style_text_font(board, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(board, lv_color_hex(0x8a97a6), 0);
    lv_obj_align(board, LV_ALIGN_TOP_RIGHT, -40, 40);

    lv_obj_t *btn = lv_button_create(scr);
    lv_obj_set_size(btn, 400, 120);
    lv_obj_set_style_radius(btn, 0, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x0098ff), 0);
    lv_obj_center(btn);
    lv_obj_add_event_cb(btn, on_tap, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_label = lv_label_create(btn);
    lv_label_set_text(btn_label, "Tap me");
    lv_obj_set_style_text_font(btn_label, &lv_font_montserrat_48, 0);
    lv_obj_center(btn_label);

    s_count = lv_label_create(scr);
    lv_label_set_text(s_count, "taps: 0");
    lv_obj_set_style_text_font(s_count, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(s_count, lv_color_hex(0xff6700), 0);
    lv_obj_align(s_count, LV_ALIGN_BOTTOM_MID, 0, -60);

    board_display_unlock();
}
