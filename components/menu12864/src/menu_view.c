/*
    The mini 12864's view (OpenTrickler's ADR-010): the navigator's screen drawn with LVGL objects in the menu's grid.
    A screen is compared with the last one drawn; only when it differs are the view's objects made again.
*/
#include <stdio.h>
#include <string.h>

#include "src/libs/qrcode/qrcodegen.h"

#include "menu_view.h"

#define VIEW_W 128
#define VIEW_H 64
#define VIEW_TITLE_BASE 9
#define VIEW_RULE_Y 11
#define VIEW_CONTENT_TOP 13
#define VIEW_ROW_H 13
#define VIEW_ROWS 4
#define VIEW_SOFTKEY_TOP 53
#define VIEW_MESSAGE_BASE 29
#define VIEW_MESSAGE_STEP 11
// The code: a module a pixel from (4, 17), four modules of glass around it; its lines at x 42
#define VIEW_CODE_X 4
#define VIEW_CODE_Y 17
#define VIEW_CODE_TEXT_X 42
#define VIEW_CODE_VERSION_MAX 4
#define VIEW_ELLIPSIS "\xE2\x80\xA6"

static lv_obj_t *view_box;
static const lv_font_t *view_regular;
static const lv_font_t *view_bold;
static int view_row_base;
static int view_dense_h;
static int view_dense_base;
static int view_dense_shown;
static int view_softkey_base;
static menu_screen_t view_drawn;
static bool view_drawn_valid;
static bool view_code_ok;

// OpenTrickler's title mark (full bars) and a choice's check, as rows of '#'
static const char *const view_bars_art[] = {"         ##", "         ##", "      ## ##", "      ## ##", "   ## ## ##",
                                            "   ## ## ##", "## ## ## ##", "## ## ## ##"};
static const char *const view_check_art[] = {"      #", "     ##", "#   ## ", "## ##  ", " ###   ", "  #    "};
static uint8_t view_bars_bits[8 * 2];
static uint8_t view_check_bits[6];
static lv_image_dsc_t view_bars;
static lv_image_dsc_t view_check;
static uint8_t view_code_bits[((VIEW_CODE_VERSION_MAX * 4 + 17) + 7) / 8 * (VIEW_CODE_VERSION_MAX * 4 + 17)];
static lv_image_dsc_t view_code;


// --- Text ---------------------------------------------------------------------------------------------------------

// The character at text[*at] (UTF-8), *at moved past it
static uint32_t view_next(const char *text, size_t *at) {
    uint8_t first = (uint8_t) text[*at];
    size_t more = first >= 0xf0 ? 3 : (first >= 0xe0 ? 2 : (first >= 0xc0 ? 1 : 0));
    uint32_t code = more == 0 ? first : first & (0x3fu >> more);
    *at += 1;
    for (size_t part = 0; part < more && text[*at] != '\0'; part += 1) {
        code = (code << 6) | ((uint8_t) text[*at] & 0x3fu);
        *at += 1;
    }
    return code;
}


static int view_width_n(const lv_font_t *font, const char *text, size_t len) {
    int width = 0;
    size_t at = 0;
    while (at < len && text[at] != '\0') {
        width += (int) lv_font_get_glyph_width(font, view_next(text, &at), 0);
    }
    return width;
}


static int view_width(const lv_font_t *font, const char *text) {
    return view_width_n(font, text, strlen(text));
}


/*
 * A text as it fits `width`: all of it, or the most that fits with an ellipsis after it, its trailing spaces dropped
 * (the mock-ups' clipped()). Its width
 */
static int view_clip(const lv_font_t *font, const char *text, int width, char *out, size_t size) {
    int whole = view_width(font, text);
    if (whole <= width) {
        snprintf(out, size, "%s", text);
        return whole;
    }
    int ellipsis = view_width(font, VIEW_ELLIPSIS);
    size_t end = 0;
    size_t at = 0;
    int w = 0;
    while (text[at] != '\0') {
        size_t next = at;
        int advance = (int) lv_font_get_glyph_width(font, view_next(text, &next), 0);
        if (w + advance + ellipsis > width || next + sizeof(VIEW_ELLIPSIS) >= size) {
            break;
        }
        w += advance;
        at = next;
        end = next;
    }
    while (end > 0 && text[end - 1] == ' ') {
        end -= 1;
    }
    memcpy(out, text, end);
    snprintf(out + end, size - end, "%s", VIEW_ELLIPSIS);
    return view_width(font, out);
}


// A text, its baseline at `base`; its width
static int view_text(const lv_font_t *font, int x, int base, const char *text, bool lit) {
    if (text[0] == '\0') {
        return 0;
    }
    lv_obj_t *label = lv_label_create(view_box);
    lv_obj_remove_style_all(label);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lit ? lv_color_black() : lv_color_white(), 0);
    lv_label_set_text(label, text);
    lv_obj_set_pos(label, x, base + 1 - (int) (font->line_height - font->base_line));
    return view_width(font, text);
}


// A text clipped to `width`, its right edge at `right`
static void view_right(const lv_font_t *font, int right, int base, const char *text, int width, bool lit) {
    char fitted[MENU_TEXT + 4];
    int w = view_clip(font, text, width, fitted, sizeof(fitted));
    view_text(font, right - w, base, fitted, lit);
}


// A text clipped to `width`, centred on the panel
static void view_centre(const lv_font_t *font, int base, const char *text, int width, bool lit) {
    char fitted[MENU_TEXT + 4];
    int w = view_clip(font, text, width, fitted, sizeof(fitted));
    view_text(font, (VIEW_W - w) / 2, base, fitted, lit);
}


// --- Shapes -------------------------------------------------------------------------------------------------------

static void view_rect(int x, int y, int w, int h, bool lit) {
    lv_obj_t *box = lv_obj_create(view_box);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    lv_obj_set_style_bg_color(box, lit ? lv_color_black() : lv_color_white(), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
}


static void view_outline(int x, int y, int w, int h) {
    lv_obj_t *box = lv_obj_create(view_box);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    lv_obj_set_style_border_color(box, lv_color_black(), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_border_opa(box, LV_OPA_COVER, 0);
}


static void view_image(const lv_image_dsc_t *image, int x, int y, bool lit) {
    lv_obj_t *obj = lv_image_create(view_box);
    lv_image_set_src(obj, image);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_style_image_recolor(obj, lit ? lv_color_black() : lv_color_white(), 0);
    lv_obj_set_style_image_recolor_opa(obj, LV_OPA_COVER, 0);
}


// A picture of '#' rows as a one-bit image (LVGL's A1, MSB first)
static void view_art(const char *const *art, int rows, uint8_t *bits, lv_image_dsc_t *image) {
    int w = (int) strlen(art[0]);
    int stride = (w + 7) / 8;
    memset(bits, 0, (size_t) (stride * rows));
    for (int r = 0; r < rows; r += 1) {
        for (int c = 0; c < w; c += 1) {
            if (art[r][c] == '#') {
                bits[r * stride + c / 8] |= (uint8_t) (0x80u >> (c % 8));
            }
        }
    }
    memset(image, 0, sizeof(*image));
    image->header.magic = LV_IMAGE_HEADER_MAGIC;
    image->header.cf = LV_COLOR_FORMAT_A1;
    image->header.w = (uint32_t) w;
    image->header.h = (uint32_t) rows;
    image->header.stride = (uint32_t) stride;
    image->data_size = (uint32_t) (stride * rows);
    image->data = bits;
}


// --- The parts of a screen -----------------------------------------------------------------------------------------

static void view_title(const menu_screen_t *screen) {
    char words[MENU_TEXT + 4];
    snprintf(words, sizeof(words), "%s%s", screen->title_back ? "< " : "", screen->title);
    bool focused = screen->title_back && screen->focus < 0;
    if (focused) {
        view_rect(0, 0, view_width(view_bold, words) + 3, VIEW_RULE_Y - 1, true);
    }
    view_text(view_bold, 1, VIEW_TITLE_BASE, words, !focused);
    if (screen->mark) {
        view_image(&view_bars, VIEW_W - 11, 1, true);
    }
    view_rect(0, VIEW_RULE_Y, VIEW_W, 1, true);
}


static void view_scrollbar(int first, int shown, int total) {
    if (total <= shown) {
        return;
    }
    int span = VIEW_H - VIEW_CONTENT_TOP;
    int length = span * shown / total;
    length = length > 4 ? length : 4;
    int rest = total - shown > 1 ? total - shown : 1;
    int at = VIEW_CONTENT_TOP + (span - length) * first / rest;
    view_rect(VIEW_W - 1, VIEW_CONTENT_TOP, 1, span, true);
    view_rect(VIEW_W - 3, at, 3, length, true);
}


static void view_list(const menu_screen_t *screen) {
    int edge = screen->row_count > VIEW_ROWS ? VIEW_W - 5 : VIEW_W - 3;
    for (int idx = 0; idx < VIEW_ROWS && screen->first + idx < screen->row_count; idx += 1) {
        int row = screen->first + idx;
        int top = VIEW_CONTENT_TOP + idx * VIEW_ROW_H;
        int base = top + view_row_base;
        bool lit = row != screen->focus;
        if (!lit) {
            view_rect(0, top, edge + 2, VIEW_ROW_H - 1, true);
        }
        int label_w = view_text(view_regular, 3, base, screen->row_label[row], lit);
        if (screen->choice) {
            if (screen->row_chosen[row]) {
                view_image(&view_check, edge - 7, top + 3, lit);
            }
            continue;
        }
        int right = edge;
        if (screen->row_opens[row]) {
            view_right(view_regular, right, base, ">", VIEW_W, lit);
            right -= view_width(view_regular, ">") + 3;
        }
        if (screen->row_value[row][0] != '\0') {
            view_right(view_regular, right, base, screen->row_value[row], right - (3 + label_w + 6), lit);
        }
    }
    view_scrollbar(screen->first, VIEW_ROWS, screen->row_count);
}


static void view_notes(const menu_screen_t *screen) {
    int width = VIEW_W - 3 - 5;
    int count = screen->row_count;
    int total = count + (screen->button[0] != '\0' ? 1 : 0);
    for (int idx = 0; idx < view_dense_shown && screen->first + idx < total; idx += 1) {
        int y = VIEW_CONTENT_TOP + idx * view_dense_h;
        int base = y + view_dense_base;
        int item = screen->first + idx;
        if (item == count) {
            if (screen->button_reached) {
                view_rect(2, y, VIEW_W - 8, view_dense_h, true);
            }
            else {
                view_outline(2, y, VIEW_W - 8, view_dense_h);
            }
            view_centre(view_regular, base, screen->button, VIEW_W * 4, !screen->button_reached);
            continue;
        }
        int key_w = view_text(view_regular, 3, base, screen->row_label[item], true);
        view_right(view_regular, 3 + width, base, screen->row_value[item], width - key_w - 6, true);
    }
    view_scrollbar(screen->first, view_dense_shown, total);
}


static void view_softkey(const char *text, bool at_left, bool focused) {
    if (text[0] == '\0') {
        return;
    }
    int width = view_width(view_regular, text) + 6;
    int x = at_left ? 0 : VIEW_W - width;
    if (focused) {
        view_rect(x, VIEW_SOFTKEY_TOP, width, VIEW_H - VIEW_SOFTKEY_TOP, true);
    }
    view_text(view_regular, x + 3, view_softkey_base, text, !focused);
}


static void view_dialog(const menu_screen_t *screen) {
    for (int idx = 0; idx < screen->row_count && idx < 3; idx += 1) {
        view_centre(view_regular, VIEW_MESSAGE_BASE + idx * VIEW_MESSAGE_STEP, screen->row_label[idx], VIEW_W - 4,
                    true);
    }
    view_softkey(screen->softkey_left, true, screen->softkey_focus == 0);
    view_softkey(screen->softkey_right, false, screen->softkey_focus == 1);
}


// The code's modules (Nayuki's encoder, LVGL's copy, as the mock-ups' Python one): false when it does not fit
static bool view_code_modules(const char *text, int *size) {
    static uint8_t temp[qrcodegen_BUFFER_LEN_FOR_VERSION(VIEW_CODE_VERSION_MAX)];
    static uint8_t modules[qrcodegen_BUFFER_LEN_FOR_VERSION(VIEW_CODE_VERSION_MAX)];
    if (!qrcodegen_encodeText(text, temp, modules, qrcodegen_Ecc_LOW, qrcodegen_VERSION_MIN, VIEW_CODE_VERSION_MAX,
                              qrcodegen_Mask_AUTO, true)) {
        return false;
    }
    int n = qrcodegen_getSize(modules);
    int stride = (n + 7) / 8;
    memset(view_code_bits, 0, sizeof(view_code_bits));
    for (int y = 0; y < n; y += 1) {
        for (int x = 0; x < n; x += 1) {
            if (qrcodegen_getModule(modules, x, y)) {
                view_code_bits[y * stride + x / 8] |= (uint8_t) (0x80u >> (x % 8));
            }
        }
    }
    memset(&view_code, 0, sizeof(view_code));
    view_code.header.magic = LV_IMAGE_HEADER_MAGIC;
    view_code.header.cf = LV_COLOR_FORMAT_A1;
    view_code.header.w = (uint32_t) n;
    view_code.header.h = (uint32_t) n;
    view_code.header.stride = (uint32_t) stride;
    view_code.data_size = (uint32_t) (stride * n);
    view_code.data = view_code_bits;
    *size = n;
    return true;
}


static void view_code_page(const menu_screen_t *screen) {
    int size = 0;
    view_code_ok = screen->code[0] != '\0' && view_code_modules(screen->code, &size);
    if (view_code_ok) {
        view_image(&view_code, VIEW_CODE_X, VIEW_CODE_Y, true);
    }
    int left = view_code_ok ? VIEW_CODE_TEXT_X : 3;
    for (int idx = 0; idx < screen->row_count; idx += 1) {
        int base = VIEW_CONTENT_TOP + idx * view_dense_h + view_dense_base + 2;
        view_text(view_regular, left, base, screen->row_label[idx], true);
        if (screen->row_value[idx][0] != '\0') {
            view_right(screen->row_bold[idx] ? view_bold : view_regular, VIEW_W - 2, base, screen->row_value[idx],
                       VIEW_W * 4, true);
        }
    }
}


// --- The calls ----------------------------------------------------------------------------------------------------

// The cap as the mock-ups take it (from "H" and "0") and the descent (the lowest of printable ASCII)
static void view_metrics(const lv_font_t *font, int *cap, int *descent) {
    lv_font_glyph_dsc_t glyph;
    *cap = 0;
    *descent = 0;
    const uint32_t caps[] = {'H', '0'};
    for (size_t idx = 0; idx < 2; idx += 1) {
        if (lv_font_get_glyph_dsc(font, &glyph, caps[idx], 0) && glyph.box_h + glyph.ofs_y > *cap) {
            *cap = glyph.box_h + glyph.ofs_y;
        }
    }
    for (uint32_t code = 33; code < 127; code += 1) {
        if (lv_font_get_glyph_dsc(font, &glyph, code, 0) && glyph.box_h > 0 && -glyph.ofs_y > *descent) {
            *descent = -glyph.ofs_y;
        }
    }
}


bool menu_view_init(lv_obj_t *parent, const lv_font_t *regular, const lv_font_t *bold) {
    view_regular = regular;
    view_bold = bold;
    int cap;
    int descent;
    view_metrics(regular, &cap, &descent);
    int height = cap + descent;
    view_row_base = (VIEW_ROW_H - 1 - height) / 2 + cap;
    view_dense_h = height + 1;
    view_dense_base = cap;
    view_dense_shown = (VIEW_H - VIEW_CONTENT_TOP) / view_dense_h;
    view_softkey_base = VIEW_SOFTKEY_TOP + (VIEW_H - VIEW_SOFTKEY_TOP - height) / 2 + cap;
    view_art(view_bars_art, 8, view_bars_bits, &view_bars);
    view_art(view_check_art, 6, view_check_bits, &view_check);

    view_box = lv_obj_create(parent);
    lv_obj_remove_style_all(view_box);
    lv_obj_set_pos(view_box, 0, 0);
    lv_obj_set_size(view_box, VIEW_W, VIEW_H);
    lv_obj_set_scrollable(view_box, false);
    lv_obj_set_hidden(view_box, true);
    return height > 0 && height < VIEW_ROW_H;
}


void menu_view_draw(const menu_screen_t *screen) {
    lv_obj_set_hidden(view_box, false);
    if (view_drawn_valid && memcmp(screen, &view_drawn, sizeof(view_drawn)) == 0) {
        return;
    }
    view_drawn = *screen;
    view_drawn_valid = true;
    lv_obj_clean(view_box);
    if (screen->kind != MENU_SCREEN_CODE) {
        view_code_ok = false;
    }
    // A code page's title has no Back and no mark: the unit is between networks
    menu_screen_t titled = *screen;
    if (screen->kind == MENU_SCREEN_CODE || screen->kind == MENU_SCREEN_DIALOG) {
        titled.title_back = false;
    }
    if (screen->kind == MENU_SCREEN_CODE) {
        titled.mark = false;
    }
    view_title(&titled);
    switch (screen->kind) {
        case MENU_SCREEN_LIST:
            view_list(screen);
            break;
        case MENU_SCREEN_NOTES:
            view_notes(screen);
            break;
        case MENU_SCREEN_DIALOG:
            view_dialog(screen);
            break;
        case MENU_SCREEN_CODE:
            view_code_page(screen);
            break;
    }
}


void menu_view_hide(void) {
    if (view_box != NULL) {
        lv_obj_set_hidden(view_box, true);
    }
}


uint8_t menu_view_list_rows(void) {
    return VIEW_ROWS;
}


uint8_t menu_view_notes_lines(void) {
    return (uint8_t) view_dense_shown;
}


bool menu_view_code_drawn(void) {
    return view_code_ok;
}


bool menu_view_code_fits(const char *text) {
    int size;
    return view_code_modules(text, &size);
}
