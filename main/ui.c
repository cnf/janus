#include "ui.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

// Screens as docs/mockups/menu.html and docs/mockups/sd_install.html. Landscape 1280x720; small
// displays (Core2 320x240) get the same screens with the COMPACT metrics, slot cards one per page (swipe).
// Square, opaque fills only (fast path on the P4 PPA). Slots are "Slot N" on screen, ota_N in logs.

#define COL_BG        0x101418
#define COL_HEADER    0x1a2028
#define COL_CARD      0x1e2630
#define COL_EMPTY     0x151a20
#define COL_BUTTON    0x2a333e
#define COL_TEXT      0xffffff
#define COL_DIM       0x8a97a6
#define COL_DIMMER    0x56616e
#define COL_FOOTER    0x6b7785
#define COL_ACTION    0x0098ff // owner: Boot bar / actions
#define COL_STATE     0xff6700 // owner: last booted / already installed / failed

// Every size on screen, per display class. LARGE is the 1280x720 design.
typedef struct {
    bool compact;                     // one card per page; header/footer drop the long texts
    int w, h;                         // display
    int header_h, footer_h, pad;      // pad = left/right screen margin
    const lv_font_t *big, *small;     // titles, names, bars / everything else
    int col_gap;                      // center column row gap
    int hdr_btn_h, back_w, install_w; // header buttons
    int row_top, row_pad, row_gap;    // slot card row
    int card_h, card_pad, card_border, name_gap, meta_gap, bar_h, tag_pad;
    int vgap, line_h, list_gap;       // image picker: subtitle + list
    int img_row_h, img_pad, img_border, img_gap, img_col_w;
    int swap_w, swap_h, swap_pad, swap_gap, btn_w, btn_gap; // confirm
    int prog_w, prog_h;                                     // progress bar
} ui_metrics_t;

static const ui_metrics_t LARGE = {
    .w = 1280, .h = 720, .header_h = 88, .footer_h = 64, .pad = 40,
    .big = &lv_font_montserrat_48, .small = &lv_font_montserrat_24, .col_gap = 28,
    .hdr_btn_h = 64, .back_w = 160, .install_w = 260,
    .row_top = 48, .row_pad = 40, .row_gap = 40,
    .card_h = 440, .card_pad = 36, .card_border = 4, .name_gap = 40, .meta_gap = 16, .bar_h = 96, .tag_pad = 12,
    .vgap = 24, .line_h = 32, .list_gap = 12,
    .img_row_h = 88, .img_pad = 28, .img_border = 8, .img_gap = 24, .img_col_w = 340,
    .swap_w = 440, .swap_h = 200, .swap_pad = 28, .swap_gap = 48, .btn_w = 360, .btn_gap = 40,
    .prog_w = 900, .prog_h = 40,
};

// 320x240. Cards are 280 wide with a 20 px margin so the next one peeks in at the edge.
static const ui_metrics_t COMPACT = {
    .compact = true,
    .w = 320, .h = 240, .header_h = 36, .footer_h = 24, .pad = 8,
    .big = &lv_font_montserrat_24, .small = &lv_font_montserrat_14, .col_gap = 8,
    .hdr_btn_h = 28, .back_w = 60, .install_w = 120,
    .row_top = 8, .row_pad = 20, .row_gap = 8,
    .card_h = 164, .card_pad = 8, .card_border = 2, .name_gap = 6, .meta_gap = 2, .bar_h = 36, .tag_pad = 4,
    .vgap = 4, .line_h = 18, .list_gap = 4,
    .img_row_h = 40, .img_pad = 8, .img_border = 4, .img_gap = 8, .img_col_w = 100,
    .swap_w = 132, .swap_h = 78, .swap_pad = 6, .swap_gap = 4, .btn_w = 120, .btn_gap = 16,
    .prog_w = 240, .prog_h = 14,
};

static const ui_metrics_t *M; // picked on the first screen() from the display width

#if LVGL_VERSION_MAJOR == 9 && LVGL_VERSION_MINOR < 3 // enum renamed in LVGL 9.3
#define LV_LABEL_LONG_MODE_DOTS LV_LABEL_LONG_DOT
#endif

static QueueHandle_t s_pick;
static lv_obj_t *s_row; // card row of the current screen (buttons page through it), or NULL

static void on_button(int b);

// ---- helpers --------------------------------------------------------------------------------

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

static void on_tap(lv_event_t *e)
{
    int v = (int)(intptr_t)lv_event_get_user_data(e);
    xQueueSend(s_pick, &v, 0);
}

static void tappable(lv_obj_t *o, int value)
{
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(o, on_tap, LV_EVENT_CLICKED, (void *)(intptr_t)value);
}

static int wait_tap(void)
{
    int v;
    xQueueReceive(s_pick, &v, portMAX_DELAY);
    return v;
}

// End a too-long label in "...". LVGL only does that once the height is fixed (an auto-height
// label wraps instead), so on compact screens pin it to one line. Large layout: unchanged.
static void one_line(lv_obj_t *l)
{
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    if (M->compact) {
        lv_obj_set_height(l, lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)));
    }
}

// Flat button with a centered label.
static lv_obj_t *button(lv_obj_t *parent, const char *text, uint32_t color, int w, int h, const lv_font_t *font)
{
    lv_obj_t *b = plain_box(parent, color);
    lv_obj_set_size(b, w, h);
    lv_obj_center(label(b, text, font, COL_TEXT));
    return b;
}

// New screen: background, header with title; returns the header (right side free for the caller).
static lv_obj_t *screen(const char *title)
{
    if (!s_pick) {
        s_pick = xQueueCreate(1, sizeof(int));
        M = lv_display_get_horizontal_resolution(board_display()) < 640 ? &COMPACT : &LARGE;
        if (board_button_count() >= 3) {
            board_set_button_cb(on_button); // lock is recursive: fine inside our own lock
        }
    }
    xQueueReset(s_pick); // drop taps meant for the previous screen

    lv_obj_t *scr = lv_screen_active();
    s_row = NULL;
    lv_obj_clean(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *header = plain_box(scr, COL_HEADER);
    lv_obj_set_size(header, LV_PCT(100), M->header_h);
    lv_obj_set_style_pad_hor(header, M->pad, 0);
    lv_obj_t *t = label(header, title, M->big, COL_TEXT);
    if (M->compact) { // leave room for Back / Install on the right
        lv_obj_set_width(t, M->w - 2 * M->pad - M->back_w - 8);
        one_line(t);
    }
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 0, 0);
    return header;
}

static void header_board(lv_obj_t *header)
{
    if (M->compact) {
        return; // no room next to the title
    }
    lv_obj_align(label(header, board_name(), M->small, COL_DIM), LV_ALIGN_RIGHT_MID, 0, 0);
}

static void header_back(lv_obj_t *header)
{
    lv_obj_t *b = button(header, "Back", COL_BUTTON, M->back_w, M->hdr_btn_h, M->small);
    lv_obj_align(b, LV_ALIGN_RIGHT_MID, 0, 0);
    tappable(b, UI_BACK);
}

static lv_obj_t *footer(const char *left, const char *right)
{
    lv_obj_t *foot = plain_box(lv_screen_active(), COL_BG);
    lv_obj_set_size(foot, LV_PCT(100), M->footer_h);
    lv_obj_set_style_pad_hor(foot, M->pad, 0);
    lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, 0);
    if (left) {
        lv_obj_align(label(foot, left, M->small, COL_FOOTER), LV_ALIGN_LEFT_MID, 0, 0);
    }
    if (right) {
        lv_obj_align(label(foot, right, M->small, COL_FOOTER), LV_ALIGN_RIGHT_MID, 0, 0);
    }
    return foot;
}

// Area between header and footer, children stacked and centered (message / confirm / progress).
static lv_obj_t *center_column(void)
{
    lv_obj_t *c = plain_box(lv_screen_active(), COL_BG);
    lv_obj_set_size(c, LV_PCT(100), M->h - M->header_h - M->footer_h);
    lv_obj_align(c, LV_ALIGN_TOP_LEFT, 0, M->header_h);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(c, M->col_gap, 0);
    lv_obj_set_style_pad_hor(c, M->pad, 0);
    return c;
}

static void mb(char *buf, size_t len, uint32_t bytes)
{
    uint32_t m = 1024 * 1024;
    snprintf(buf, len, "%" PRIu32 ".%" PRIu32 " MB", bytes / m, (bytes % m) * 10 / m);
}

// IDF compile date "Dec  1 2026" -> "2026-12-01" (unchanged if it doesn't parse).
static void iso_date(char *buf, size_t len, const char *idf_date)
{
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char mon[4] = {0};
    int day, year;
    const char *m;
    if (sscanf(idf_date, "%3s %d %d", mon, &day, &year) == 3 && (m = strstr(months, mon)) != NULL &&
        strlen(mon) == 3) {
        char iso[32]; // roomy: GCC can't bound the ints, and the caller's buffer is 16
        snprintf(iso, sizeof(iso), "%04d-%02d-%02d", year, (int)(m - months) / 3 + 1, day);
        snprintf(buf, len, "%.10s", iso);
    } else {
        snprintf(buf, len, "%s", idf_date);
    }
}

static void slot_name(char *buf, size_t len, uint8_t ota_slot)
{
    snprintf(buf, len, "Slot %u", ota_slot);
}

// ---- boot menu ------------------------------------------------------------------------------

static void on_card(lv_event_t *e)
{
    lv_obj_t *card = lv_event_get_current_target(e);
    lv_obj_t *bar = lv_obj_get_user_data(card);
    lv_obj_t *text = bar ? lv_obj_get_child(bar, 0) : NULL;
    if (text && strcmp(lv_label_get_text(text), "Boot") == 0) {
        lv_label_set_text(text, "Booting...");
    }
    on_tap(e);
}

// One card per slot. `bar_text` NULL = no action bar (empty slot in the menu).
static lv_obj_t *card(lv_obj_t *row, const launcher_guest_t *g, bool last, const char *bar_text, bool size_only)
{
    lv_obj_t *c = plain_box(row, g->present ? COL_CARD : COL_EMPTY);
    if (M->compact) {
        lv_obj_set_width(c, M->w - 2 * M->row_pad); // one per page
    } else {
        lv_obj_set_flex_grow(c, 1);
    }
    lv_obj_set_height(c, LV_PCT(100));
    lv_obj_set_style_pad_all(c, M->card_pad, 0);
    lv_obj_set_style_border_width(c, M->card_border, 0);
    lv_obj_set_style_border_color(c, lv_color_hex(last ? COL_STATE : (g->present ? COL_CARD : COL_EMPTY)), 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);

    // Top line: slot name, "last booted" tag on the right.
    lv_obj_t *top = plain_box(c, g->present ? COL_CARD : COL_EMPTY);
    lv_obj_set_size(top, LV_PCT(100), LV_SIZE_CONTENT);
    char slot[16];
    slot_name(slot, sizeof(slot), g->ota_slot);
    lv_obj_align(label(top, slot, M->small, COL_DIM), LV_ALIGN_LEFT_MID, 0, 0);
    if (last) {
        lv_obj_t *tag = plain_box(top, COL_STATE);
        lv_obj_set_size(tag, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_hor(tag, M->tag_pad, 0);
        lv_obj_set_style_pad_ver(tag, 2, 0);
        label(tag, "last booted", M->small, COL_TEXT);
        lv_obj_align(tag, LV_ALIGN_RIGHT_MID, 0, 0);
    }

    lv_obj_t *name = label(c, g->present ? g->label : "empty", M->big,
                           g->present ? COL_TEXT : COL_DIMMER);
    lv_obj_set_width(name, LV_PCT(100));
    one_line(name);
    lv_obj_set_style_margin_top(name, M->name_gap, 0);

    char meta[192], size[24], total[24], date[16];
    mb(total, sizeof(total), g->slot_size);
    if (g->present && !size_only) {
        mb(size, sizeof(size), g->image_size);
        snprintf(meta, sizeof(meta), "%s  -  IDF %s\n%s of %s", g->version, g->idf_ver, size, total);
    } else if (g->present) {
        iso_date(date, sizeof(date), g->date);
        snprintf(meta, sizeof(meta), "%s  -  IDF %s  -  built %s\nslot size %s", g->version, g->idf_ver, date,
                 total);
    } else {
        snprintf(meta, sizeof(meta), "slot size %s", total);
    }
    if (g->present || size_only) {
        lv_obj_t *m = label(c, meta, M->small, COL_DIM);
        lv_obj_set_width(m, LV_PCT(100));
        lv_obj_set_style_margin_top(m, M->meta_gap, 0);
    }

    if (!bar_text) {
        return c; // not clickable
    }
    lv_obj_t *spacer = plain_box(c, g->present ? COL_CARD : COL_EMPTY);
    lv_obj_set_width(spacer, 1);
    lv_obj_set_flex_grow(spacer, 1);

    lv_obj_t *bar = button(c, bar_text, COL_ACTION, 0, M->bar_h, M->big);
    lv_obj_set_width(bar, LV_PCT(100));
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE); // the whole card is the target

    lv_obj_set_user_data(c, bar);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(c, on_card, LV_EVENT_CLICKED, (void *)(intptr_t)g->ota_slot);
    return c;
}

static lv_obj_t *card_row(void)
{
    lv_obj_t *row = plain_box(lv_screen_active(), COL_BG);
    lv_obj_set_size(row, LV_PCT(100), M->card_h + M->row_top);
    lv_obj_align(row, LV_ALIGN_TOP_LEFT, 0, M->header_h);
    lv_obj_set_style_pad_top(row, M->row_top, 0);
    lv_obj_set_style_pad_hor(row, M->row_pad, 0);
    lv_obj_set_style_pad_column(row, M->row_gap, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    if (M->compact) { // swipe between cards, one per page; a swipe never counts as a tap
        lv_obj_add_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(row, LV_OBJ_FLAG_SCROLL_ONE);
        lv_obj_set_scroll_dir(row, LV_DIR_HOR);
        lv_obj_set_scroll_snap_x(row, LV_SCROLL_SNAP_CENTER);
        lv_obj_set_scrollbar_mode(row, LV_SCROLLBAR_MODE_OFF);
    }
    s_row = row;
    return row;
}

// Board buttons (Core2: A / B / C under the screen) on a card row: previous / tap / next.
// Runs in the LVGL task with the lock held.
static void on_button(int b)
{
    if (!s_row || !M->compact) {
        return; // no paging on the large layout (all cards visible)
    }
    int n = (int)lv_obj_get_child_count(s_row);
    int step = M->w - 2 * M->row_pad + M->row_gap;
    int cur = (lv_obj_get_scroll_x(s_row) + step / 2) / step;
    if (b == 0 && cur > 0) {
        lv_obj_scroll_to_x(s_row, (cur - 1) * step, LV_ANIM_ON);
    } else if (b == 2 && cur < n - 1) {
        lv_obj_scroll_to_x(s_row, (cur + 1) * step, LV_ANIM_ON);
    } else if (b == 1 && cur >= 0 && cur < n) {
        lv_obj_t *c = lv_obj_get_child(s_row, cur);
        if (lv_obj_has_flag(c, LV_OBJ_FLAG_CLICKABLE)) {
            lv_obj_send_event(c, LV_EVENT_CLICKED, NULL); // same path as a tap on the card
        }
    }
}

int ui_run_menu(const launcher_guest_t *guests, int count, int selected, const char *footer_text)
{
    board_display_lock(0);
    lv_obj_t *header = screen("Janus");
    lv_obj_t *install = button(header, "Install from SD", COL_BUTTON, M->install_w, M->hdr_btn_h, M->small);
    lv_obj_align(install, LV_ALIGN_RIGHT_MID, 0, 0);
    tappable(install, UI_MENU_INSTALL);
    if (!M->compact) {
        lv_obj_align_to(label(header, board_name(), M->small, COL_DIM), install, LV_ALIGN_OUT_LEFT_MID, -32, 0);
    }

    lv_obj_t *row = card_row();
    int last_index = -1;
    for (int i = 0; i < count; i++) {
        bool last = guests[i].present && guests[i].ota_slot == selected;
        card(row, &guests[i], last, guests[i].present ? "Boot" : NULL, false);
        if (last) {
            last_index = i;
        }
    }
    if (count == 0) {
        lv_obj_center(label(row, "No guest slots in the partition table", M->small, COL_DIM));
    }
    if (M->compact && last_index > 0) { // open on the last booted slot
        lv_obj_update_layout(row);
        lv_obj_scroll_to_x(row, last_index * (M->w - 2 * M->row_pad + M->row_gap), LV_ANIM_OFF);
    }
    footer("RESET returns here", footer_text);
    board_display_unlock();

    int v = wait_tap();
    if (v != UI_MENU_INSTALL) {
        vTaskDelay(pdMS_TO_TICKS(100)); // let "Booting..." reach the panel
    }
    return v;
}

// ---- install screens ------------------------------------------------------------------------

void ui_message(const char *title, const char *text, bool back)
{
    board_display_lock(0);
    lv_obj_t *header = screen(title);
    if (back) {
        header_back(header);
    } else {
        header_board(header);
    }
    lv_obj_t *col = center_column();
    lv_obj_t *t = label(col, text, M->small, COL_DIM);
    lv_obj_set_width(t, LV_PCT(100)); // wrap on small screens
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    board_display_unlock();
    if (back) {
        wait_tap();
    }
}

int ui_pick_slot(const launcher_guest_t *guests, int count)
{
    board_display_lock(0);
    header_back(screen("Install: pick a slot"));
    lv_obj_t *row = card_row();
    for (int i = 0; i < count; i++) {
        card(row, &guests[i], false, guests[i].present ? "Replace" : "Install", true);
    }
    footer(M->compact ? "Only app slots are written." :
                        "Only app slots can be written. Bootloader, table and launcher are never touched.",
           NULL);
    board_display_unlock();
    return wait_tap();
}

// Why an image can't go into this slot, or NULL if it can.
static const char *refuse_reason(const launcher_image_t *m, const launcher_guest_t *slot, bool same, char *buf,
                                 size_t len)
{
    switch (m->status) {
    case LAUNCHER_IMG_OK:
        break;
    case LAUNCHER_IMG_WRONG_CHIP:
        snprintf(buf, len, "built for %s", launcher_chip_name(m->chip_id));
        return buf;
    default:
        return launcher_img_status_str(m->status);
    }
    if (m->image_len > slot->slot_size) {
        return "too big for the slot";
    }
    return same ? "already installed" : NULL;
}

static void image_row(lv_obj_t *list, int index, const launcher_image_t *m, const launcher_guest_t *slot, bool same)
{
    char why_buf[32];
    const char *why = refuse_reason(m, slot, same, why_buf, sizeof(why_buf));
    bool ok = why == NULL;
    uint32_t bg = (ok || same) ? COL_CARD : COL_EMPTY;

    lv_obj_t *r = plain_box(list, bg);
    lv_obj_set_size(r, LV_PCT(100), M->img_row_h);
    lv_obj_set_style_pad_hor(r, M->img_pad, 0);
    lv_obj_set_style_pad_column(r, M->img_gap, 0);
    lv_obj_set_style_border_side(r, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_width(r, M->img_border, 0);
    lv_obj_set_style_border_color(r, lv_color_hex(ok ? COL_ACTION : (same ? COL_STATE : COL_EMPTY)), 0);

    // Name: from the image; file name (without .bin) when the image has no app description.
    char name[64];
    if (m->label[0]) {
        snprintf(name, sizeof(name), "%s", m->label);
    } else {
        snprintf(name, sizeof(name), "%.*s", (int)(strlen(m->file) > 4 ? strlen(m->file) - 4 : strlen(m->file)),
                 m->file);
    }

    if (M->compact) { // two full-width lines: name + version / reason, or size + file
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        char line[128], size[24];
        snprintf(line, sizeof(line), "%s %s", name, m->label[0] ? m->version : "");
        lv_obj_t *n = label(r, line, M->small, (ok || same) ? COL_TEXT : COL_DIMMER);
        lv_obj_set_width(n, LV_PCT(100));
        one_line(n);
        if (why) {
            snprintf(line, sizeof(line), "%s", why);
        } else {
            mb(size, sizeof(size), m->image_len);
            snprintf(line, sizeof(line), "%s  -  %s", size, m->file);
        }
        lv_obj_t *d = label(r, line, M->small, why ? COL_STATE : COL_DIM);
        lv_obj_set_width(d, LV_PCT(100));
        one_line(d);
        if (ok) {
            tappable(r, index);
        }
        return;
    }

    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *n = label(r, name, M->small, (ok || same) ? COL_TEXT : COL_DIMMER);
    lv_obj_set_width(n, M->img_col_w);
    one_line(n);

    // Two lines: version . build date / IDF . size (never wraps).
    char meta[128], date[16], size[24];
    if (m->label[0]) {
        iso_date(date, sizeof(date), m->date);
        mb(size, sizeof(size), m->image_len);
        snprintf(meta, sizeof(meta), "%s  -  %s\nIDF %s  -  %s", m->version, date, m->idf_ver, size);
    } else if (m->status == LAUNCHER_IMG_WRONG_CHIP) {
        snprintf(meta, sizeof(meta), "%s", launcher_chip_name(m->chip_id));
    } else {
        meta[0] = '\0';
    }
    lv_obj_t *mt = label(r, meta, M->small, COL_DIM);
    lv_obj_set_flex_grow(mt, 1);
    one_line(mt);

    // Right: file name hint, or the reason it can't be picked.
    char right[96];
    if (why) {
        snprintf(right, sizeof(right), "%s", why);
    } else {
        snprintf(right, sizeof(right), "%s%s", m->file, m->merged ? "\n(app from merged image)" : "");
    }
    lv_obj_t *rt = label(r, right, M->small, why ? COL_STATE : COL_FOOTER);
    lv_obj_set_width(rt, M->img_col_w);
    one_line(rt);
    lv_obj_set_style_text_align(rt, LV_TEXT_ALIGN_RIGHT, 0);

    if (ok) {
        tappable(r, index);
    }
}

int ui_pick_image(const launcher_guest_t *slot, const launcher_image_t *imgs, const bool *same, int n,
                  const char *dir_name)
{
    char title[48], sub[160], total[24], date[16];
    snprintf(title, sizeof(title), M->compact ? "Install to Slot %u" : "Install into Slot %u", slot->ota_slot);
    mb(total, sizeof(total), slot->slot_size);

    board_display_lock(0);
    header_back(screen(title));

    if (slot->present) {
        iso_date(date, sizeof(date), slot->date);
        snprintf(sub, sizeof(sub), "Now in Slot %u: %s %s  -  built %s  -  slot %s", slot->ota_slot, slot->label,
                 slot->version, date, total);
    } else {
        snprintf(sub, sizeof(sub), "Slot %u is empty  -  slot %s", slot->ota_slot, total);
    }
    lv_obj_t *s = label(lv_screen_active(), sub, M->small, COL_DIM);
    lv_obj_set_width(s, M->w - 2 * M->pad);
    one_line(s);
    lv_obj_align(s, LV_ALIGN_TOP_LEFT, M->pad, M->header_h + M->vgap);

    // Scrolling list (6 rows visible on the large layout).
    lv_obj_t *list = plain_box(lv_screen_active(), COL_BG);
    int top = M->header_h + M->vgap + M->line_h + M->vgap;
    lv_obj_set_size(list, M->w - 2 * M->pad, M->h - top - M->footer_h);
    lv_obj_align(list, LV_ALIGN_TOP_LEFT, M->pad, top);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, M->list_gap, 0);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    for (int i = 0; i < n; i++) {
        image_row(list, i, &imgs[i], slot, same[i]);
    }

    char foot[64];
    snprintf(foot, sizeof(foot), "%d image%s in /%s/", n, n == 1 ? "" : "s", dir_name);
    footer(foot, NULL);
    board_display_unlock();
    return wait_tap();
}

static void swap_box(lv_obj_t *parent, const char *top, const char *name, const char *meta, bool old)
{
    lv_obj_t *b = plain_box(parent, COL_CARD);
    lv_obj_set_size(b, M->swap_w, M->swap_h);
    lv_obj_set_style_pad_all(b, M->swap_pad, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(b, M->compact ? 2 : 10, 0);
    lv_obj_t *t = label(b, top, M->small, COL_DIM);
    lv_obj_set_width(t, LV_PCT(100));
    one_line(t);
    lv_obj_t *n = label(b, name, M->big, old ? COL_DIM : COL_TEXT);
    lv_obj_set_width(n, LV_PCT(100));
    one_line(n);
    if (old) {
        lv_obj_set_style_text_decor(n, LV_TEXT_DECOR_STRIKETHROUGH, 0);
    }
    lv_obj_t *m = label(b, meta, M->small, COL_DIM);
    lv_obj_set_width(m, LV_PCT(100));
    one_line(m);
}

// Compact confirm: one full-width box per side, two lines each (the side-by-side boxes don't fit).
static void swap_lines(lv_obj_t *parent, const char *line1, const char *line2, bool old)
{
    lv_obj_t *b = plain_box(parent, COL_CARD);
    lv_obj_set_size(b, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(b, M->swap_pad, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(b, 2, 0);
    lv_obj_set_style_border_side(b, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_width(b, M->img_border, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(old ? COL_DIMMER : COL_ACTION), 0);
    lv_obj_t *a = label(b, line1, M->small, old ? COL_DIM : COL_TEXT);
    lv_obj_set_width(a, LV_PCT(100));
    one_line(a);
    lv_obj_t *c = label(b, line2, M->small, COL_DIM);
    lv_obj_set_width(c, LV_PCT(100));
    one_line(c);
}

bool ui_confirm(const launcher_guest_t *slot, const launcher_image_t *img)
{
    char title[48], top[48], meta[160], date[16], size[24], warn[96];
    snprintf(title, sizeof(title), M->compact ? "Install to Slot %u" : "Install into Slot %u", slot->ota_slot);

    board_display_lock(0);
    header_board(screen(title));
    lv_obj_t *col = center_column();

    if (M->compact) {
        char l1[160];
        if (slot->present) {
            snprintf(l1, sizeof(l1), "Now: %s %s", slot->label, slot->version);
            snprintf(meta, sizeof(meta), "IDF %s  -  erased", slot->idf_ver);
        } else {
            snprintf(l1, sizeof(l1), "Now: empty");
            meta[0] = '\0';
        }
        swap_lines(col, l1, meta, true);
        iso_date(date, sizeof(date), img->date);
        mb(size, sizeof(size), img->image_len);
        snprintf(l1, sizeof(l1), "New: %s %s", img->label, img->version);
        snprintf(meta, sizeof(meta), "%s  -  %s  -  %s", date, size, img->file);
        swap_lines(col, l1, meta, false);
        label(col, "Settings (NVS) are kept.", M->small, COL_DIM);
    } else {
        lv_obj_t *swap = plain_box(col, COL_BG);
        lv_obj_set_size(swap, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(swap, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(swap, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(swap, M->swap_gap, 0);

        snprintf(top, sizeof(top), "Slot %u now", slot->ota_slot);
        if (slot->present) {
            snprintf(meta, sizeof(meta), "%s  -  IDF %s", slot->version, slot->idf_ver);
            swap_box(swap, top, slot->label, meta, true);
            snprintf(warn, sizeof(warn), "The current app in Slot %u is erased. Settings (NVS) are kept.",
                     slot->ota_slot);
        } else {
            swap_box(swap, top, "empty", "", true);
            snprintf(warn, sizeof(warn), "Settings (NVS) are kept.");
        }
        label(swap, LV_SYMBOL_RIGHT, M->big, COL_ACTION);
        iso_date(date, sizeof(date), img->date);
        mb(size, sizeof(size), img->image_len);
        snprintf(meta, sizeof(meta), "%s  -  %s  -  %s", img->version, date, size);
        swap_box(swap, img->file, img->label, meta, false);

        lv_obj_t *w = label(col, warn, M->small, COL_DIM);
        lv_obj_set_width(w, LV_PCT(100));
        lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_CENTER, 0);
    }

    lv_obj_t *buttons = plain_box(col, COL_BG);
    lv_obj_set_size(buttons, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(buttons, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(buttons, M->btn_gap, 0);
    tappable(button(buttons, "Cancel", COL_BUTTON, M->btn_w, M->bar_h, M->big), 0);
    tappable(button(buttons, "Install", COL_ACTION, M->btn_w, M->bar_h, M->big), 1);
    board_display_unlock();
    return wait_tap() == 1;
}

static lv_obj_t *s_bar_fill, *s_bar_text;
static uint32_t s_last_done;

void ui_progress(const launcher_guest_t *slot, const launcher_image_t *img)
{
    char title[48], name[96];
    snprintf(title, sizeof(title), M->compact ? "Installing Slot %u" : "Installing into Slot %u", slot->ota_slot);
    snprintf(name, sizeof(name), "%s %s", img->label, img->version);

    board_display_lock(0);
    header_board(screen(title));
    lv_obj_t *col = center_column();
    lv_obj_t *n = label(col, name, M->big, COL_TEXT);
    lv_obj_set_width(n, M->w - 2 * M->pad);
    one_line(n);
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *bar = plain_box(col, COL_CARD);
    lv_obj_set_size(bar, M->prog_w, M->prog_h);
    s_bar_fill = plain_box(bar, COL_ACTION);
    lv_obj_set_size(s_bar_fill, 0, LV_PCT(100));
    s_bar_text = label(col, "Checking the image...", M->small, COL_TEXT);
    label(col, "Don't remove the card or power off.", M->small, COL_DIM);
    s_last_done = 0;
    board_display_unlock();
}

void ui_progress_set(uint32_t done, uint32_t total)
{
    if (!s_bar_fill || (done != 0 && done != total && done - s_last_done < 128 * 1024)) {
        return; // redraw every 128 KB
    }
    s_last_done = done;
    char text[64], d[24], t[24];
    if (done == 0) {
        snprintf(text, sizeof(text), "Erasing...");
    } else {
        mb(d, sizeof(d), done);
        mb(t, sizeof(t), total);
        snprintf(text, sizeof(text), "Writing %s of %s", d, t);
    }
    board_display_lock(0);
    lv_obj_set_width(s_bar_fill, total ? (int32_t)((uint64_t)M->prog_w * done / total) : 0);
    lv_label_set_text(s_bar_text, text);
    board_display_unlock();
}

void ui_result(bool ok, const launcher_guest_t *slot, const launcher_image_t *img, bool slot_empty,
               const char *detail)
{
    char big[96], text[160];
    if (ok) {
        snprintf(big, sizeof(big), "%s %s is in Slot %u", img->label, img->version, slot->ota_slot);
        snprintf(text, sizeof(text), "Verified (SHA-256 matches). Press RESET to return to the menu.");
    } else {
        if (slot_empty) {
            snprintf(big, sizeof(big), "Slot %u is now empty", slot->ota_slot);
        } else {
            snprintf(big, sizeof(big), "Slot %u was not changed", slot->ota_slot);
        }
        snprintf(text, sizeof(text), "%s. Press RESET to return to the menu.", detail);
    }

    board_display_lock(0);
    header_board(screen(ok ? "Installed" : "Install failed"));
    s_bar_fill = NULL;
    lv_obj_t *col = center_column();
    lv_obj_t *b = label(col, big, M->big, ok ? COL_ACTION : COL_STATE);
    lv_obj_set_width(b, M->w - 2 * M->pad);
    one_line(b);
    lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *t = label(col, text, M->small, COL_DIM);
    lv_obj_set_width(t, LV_PCT(100)); // wrap on small screens
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    board_display_unlock();

    for (;;) {
        vTaskDelay(portMAX_DELAY); // owner presses RESET (also hands the card over cleanly)
    }
}
