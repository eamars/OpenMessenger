/*
    The screens' drawing, on LVGL (ADR-003, gate 2) through the driver (gate 1).

    Each screen draws as before, through these calls, and each call is an LVGL object, in the order called: a
    rectangle a box, text a label in our own fonts, a picture (the figure, an icon, the QR code) an image. A screen
    draws itself whole each time; its calls are listed, and at its flush the list is laid against the last screen's,
    item by item: an item unchanged keeps its object, a changed one gets a new object in its place, so LVGL draws
    again only what changed. A screen drawn again unchanged (a tick, the clock each second) costs no drawing at all.

    Single pixels (frame_set: an icon's art, the bubble, the QR code) are gathered into a picture of their own until
    the next call of another kind, so a screen's layers stay in the order it drew them.

    The fonts are the blobs the screens already draw with (font.c, made from the BDF files in fonts/), read by LVGL
    through a font of its own kind here: no second conversion, the Chinese face once, the same pixels as the mock-ups.
*/
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "frame.h"
#include "menu_view.h"
#include "mini12864_lvgl.h"

#define TAG "Frame"

// The fonts LVGL reads: each blob as it is, and struck twice for bold (text_draw's bold, Panel.text's)
#define FRAME_FONTS 8
// A screen's items at most, and the bytes of their texts and pictures (a list of four rows is some 25 items and 1 KB)
#define FRAME_ITEMS 128
#define FRAME_DATA 12288
// A label's text at most, as UTF-8: a screen's line, a few times over
#define FRAME_TEXT_MAX 640

typedef struct {
    const font_t *source;
    bool strike;
    lv_font_t font;
} frame_font_t;

typedef enum {
    FRAME_RECT = 0,
    FRAME_OUTLINE,
    FRAME_PICTURE,      // a one-bit picture, its rows of (w + 7) / 8 bytes in the data
    FRAME_TEXT,         // UTF-8 in the data, its font and its baseline's place
    FRAME_GREY,         // a picture of grey, a byte a pixel in the data (the hello, ADR-003 gate 3)
} frame_kind_t;

typedef struct {
    frame_kind_t kind;
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
    bool lit;
    bool bold;
    const font_t *font;
    uint16_t at;        // its data in the list's bytes
    uint16_t len;
    lv_obj_t *obj;
} frame_item_t;

typedef struct {
    frame_item_t items[FRAME_ITEMS];
    size_t count;
    uint8_t data[FRAME_DATA];
    size_t used;
    bool full;          // an item did not fit: the screen is drawn whole
} frame_list_t;

static frame_font_t frame_fonts[FRAME_FONTS];
static size_t frame_font_count;

static lv_display_t *frame_display;
static lv_obj_t *frame_screen;
// The items' objects, in a layer of their own over the screen: the menu's view has its own
static lv_obj_t *frame_layer;
// The screen shown and the one being drawn, in PSRAM (some 16 KB each)
static frame_list_t *frame_shown;
static frame_list_t *frame_drawn;
static char frame_what[FRAME_WHAT_MAX];
static bool frame_bright = true;
static bool frame_shown_bright = true;
static SemaphoreHandle_t frame_lock;
static int64_t frame_cleared_at;
static frame_times_t frame_times_now;

// The single pixels since the last call of another kind: ink and glass, a bit a pixel, and the box they span
static uint8_t frame_dots[2][DISPLAY_FRAME_BYTES];
static int frame_dots_x0;
static int frame_dots_y0;
static int frame_dots_x1;
static int frame_dots_y1;


// --- The fonts --------------------------------------------------------------------------------------------------

static int64_t frame_refr_at;
static int64_t frame_render_at;
static uint32_t frame_layout_us;
static uint32_t frame_render_us;
static uint32_t frame_areas;


static void frame_display_event(lv_event_t *event) {
    lv_event_code_t code = lv_event_get_code(event);
    int64_t now = esp_timer_get_time();
    if (code == LV_EVENT_REFR_START) {
        frame_refr_at = now;
    }
    else if (code == LV_EVENT_RENDER_START) {
        frame_render_at = now;
        frame_layout_us = (uint32_t) (now - frame_refr_at);
    }
    else if (code == LV_EVENT_RENDER_READY) {
        frame_render_us = (uint32_t) (now - frame_render_at);
    }
    else if (code == LV_EVENT_FLUSH_START) {
        frame_areas += 1;
    }
}


static uint32_t frame_dsc_calls;
static uint32_t frame_bitmap_calls;
static uint32_t frame_bitmap_us;


static bool frame_font_dsc(const lv_font_t *font, lv_font_glyph_dsc_t *dsc, uint32_t letter, uint32_t next) {
    (void) next;
    frame_dsc_calls += 1;
    const frame_font_t *own = font->dsc;
    font_glyph_t glyph;
    font_glyph(own->source, letter, &glyph);
    int strike = own->strike ? 1 : 0;
    dsc->resolved_font = font;
    dsc->gid.index = letter;
    dsc->format = LV_FONT_GLYPH_FORMAT_A8;
    dsc->adv_w = (uint16_t) (glyph.dx + strike);
    dsc->box_w = (uint16_t) (glyph.w > 0 ? glyph.w + strike : 0);
    dsc->box_h = glyph.h;
    dsc->ofs_x = glyph.xoff;
    dsc->ofs_y = glyph.yoff;
    dsc->stride = 0;
    dsc->is_placeholder = 0;
    return true;
}


// The glyph's pixels as LVGL draws them: a byte a pixel, 255 ink; struck twice, each pixel also a pixel right
static const void *frame_font_bitmap(lv_font_glyph_dsc_t *dsc, lv_draw_buf_t *buf) {
    int64_t start = esp_timer_get_time();
    frame_bitmap_calls += 1;
    const frame_font_t *own = dsc->resolved_font->dsc;
    font_glyph_t glyph;
    font_glyph(own->source, dsc->gid.index, &glyph);
    uint32_t stride = buf->header.stride;
    int w = glyph.w;
    for (int r = 0; r < glyph.h; r += 1) {
        uint8_t *row = buf->data + r * stride;
        memset(row, 0, dsc->box_w);
        for (int c = 0; c < w; c += 1) {
            bool on;
            if (glyph.bits == NULL) {
                // A character the font lacks: the "0"'s box, drawn as its outline (panel.py's box)
                on = r == 0 || r == glyph.h - 1 || c == 0 || c == w - 1;
            }
            else {
                int at = r * w + c;
                on = (glyph.bits[at >> 3] >> (7 - (at & 7))) & 1;
            }
            if (on) {
                row[c] = 255;
                if (own->strike) {
                    row[c + 1] = 255;
                }
            }
        }
    }
    frame_bitmap_us += (uint32_t) (esp_timer_get_time() - start);
    return buf;
}


// LVGL's font for a blob: its line from the highest glyph's top to the lowest's foot, so nothing is clipped
const lv_font_t *frame_lv_font(const font_t *source, bool strike) {
    for (size_t idx = 0; idx < frame_font_count; idx += 1) {
        if (frame_fonts[idx].source == source && frame_fonts[idx].strike == strike) {
            return &frame_fonts[idx].font;
        }
    }
    if (frame_font_count == FRAME_FONTS) {
        ESP_LOGE(TAG, "more than %d fonts", FRAME_FONTS);
        return &frame_fonts[0].font;
    }
    int top = source->zero.h + source->zero.yoff;
    int bottom = source->zero.yoff;
    for (const font_t *face = source; face != NULL; face = face->fallback) {
        for (uint32_t idx = 0; idx < face->count; idx += 1) {
            const uint8_t *entry = face->index + (size_t) idx * 16;
            int h = entry[10];
            int yoff = (int8_t) entry[12];
            top = h + yoff > top ? h + yoff : top;
            bottom = yoff < bottom ? yoff : bottom;
        }
    }
    frame_font_t *own = &frame_fonts[frame_font_count++];
    own->source = source;
    own->strike = strike;
    memset(&own->font, 0, sizeof(own->font));
    own->font.dsc = own;
    own->font.get_glyph_dsc = frame_font_dsc;
    own->font.get_glyph_bitmap = frame_font_bitmap;
    own->font.line_height = top - bottom;
    own->font.base_line = -bottom;
    return &own->font;
}


// --- The list of a screen's items ------------------------------------------------------------------------------

static frame_item_t *frame_add(frame_kind_t kind, int x, int y, int w, int h, bool lit, const void *data,
                               size_t len) {
    frame_list_t *list = frame_drawn;
    if (list->count == FRAME_ITEMS || list->used + len > FRAME_DATA) {
        if (!list->full) {
            ESP_LOGE(TAG, "a screen of more than %d items or %d bytes: the rest left out", FRAME_ITEMS, FRAME_DATA);
        }
        list->full = true;
        return NULL;
    }
    frame_item_t *item = &list->items[list->count++];
    memset(item, 0, sizeof(*item));
    item->kind = kind;
    item->x = (int16_t) x;
    item->y = (int16_t) y;
    item->w = (int16_t) w;
    item->h = (int16_t) h;
    item->lit = lit;
    item->at = (uint16_t) list->used;
    item->len = (uint16_t) len;
    if (len > 0) {
        memcpy(list->data + list->used, data, len);
        list->used += len;
    }
    return item;
}


static bool frame_same(const frame_list_t *a, const frame_item_t *x, const frame_list_t *b, const frame_item_t *y) {
    return x->kind == y->kind && x->x == y->x && x->y == y->y && x->w == y->w && x->h == y->h && x->lit == y->lit &&
           x->bold == y->bold && x->font == y->font && x->len == y->len &&
           memcmp(a->data + x->at, b->data + y->at, x->len) == 0;
}


static void frame_free_image(lv_event_t *event) {
    lv_free(lv_event_get_user_data(event));
}


// A label's glyphs may reach a pixel or two past its box (a negative offset, a box wider than its advance): what
// LVGL clears when it goes covers them
static void frame_label_margin(lv_event_t *event) {
    lv_event_set_ext_draw_size(event, 2);
}


static lv_obj_t *frame_make(const frame_list_t *list, const frame_item_t *item) {
    const uint8_t *data = list->data + item->at;
    lv_color_t colour = item->lit ? lv_color_black() : lv_color_white();
    if (item->kind == FRAME_RECT || item->kind == FRAME_OUTLINE) {
        lv_obj_t *box = lv_obj_create(frame_layer);
        lv_obj_remove_style_all(box);
        lv_obj_set_pos(box, item->x, item->y);
        lv_obj_set_size(box, item->w, item->h);
        if (item->kind == FRAME_RECT) {
            lv_obj_set_style_bg_color(box, colour, 0);
            lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        }
        else {
            lv_obj_set_style_border_color(box, colour, 0);
            lv_obj_set_style_border_width(box, 1, 0);
            lv_obj_set_style_border_opa(box, LV_OPA_COVER, 0);
        }
        return box;
    }
    if (item->kind == FRAME_PICTURE || item->kind == FRAME_GREY) {
        // The image's header and its data in one block, freed with the image
        lv_image_dsc_t *image = lv_malloc(sizeof(lv_image_dsc_t) + item->len);
        if (image == NULL) {
            ESP_LOGE(TAG, "LVGL's heap: no room for a %d x %d picture", item->w, item->h);
            return NULL;
        }
        memset(image, 0, sizeof(*image));
        memcpy(image + 1, data, item->len);
        image->header.magic = LV_IMAGE_HEADER_MAGIC;
        bool grey = item->kind == FRAME_GREY;
        image->header.cf = grey ? LV_COLOR_FORMAT_L8 : LV_COLOR_FORMAT_A1;
        image->header.w = (uint32_t) item->w;
        image->header.h = (uint32_t) item->h;
        image->header.stride = grey ? (uint32_t) item->w : (uint32_t) (item->w + 7) / 8;
        image->data_size = item->len;
        image->data = (const uint8_t *) (image + 1);
        lv_obj_t *obj = lv_image_create(frame_layer);
        lv_obj_add_event_cb(obj, frame_free_image, LV_EVENT_DELETE, image);
        lv_image_set_src(obj, image);
        lv_obj_set_pos(obj, item->x, item->y);
        if (!grey) {
            lv_obj_set_style_image_recolor(obj, colour, 0);
            lv_obj_set_style_image_recolor_opa(obj, LV_OPA_COVER, 0);
        }
        return obj;
    }
    char text[FRAME_TEXT_MAX + 1];
    memcpy(text, data, item->len);
    text[item->len] = '\0';
    const lv_font_t *font = frame_lv_font(item->font, item->bold);
    lv_obj_t *label = lv_label_create(frame_layer);
    lv_obj_remove_style_all(label);
    lv_obj_add_event_cb(label, frame_label_margin, LV_EVENT_REFR_EXT_DRAW_SIZE, NULL);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, colour, 0);
    lv_label_set_text(label, text);
    // Placed by its baseline, as the mock-ups place text
    lv_obj_set_pos(label, item->x, item->y + 1 - (int) (font->line_height - font->base_line));
    return label;
}


// The screen drawn laid against the one shown: unchanged items keep their objects, the rest are made anew in their
// places; LVGL draws again only where an object went or came
static void frame_commit(void) {
    frame_list_t *was = frame_shown;
    frame_list_t *now = frame_drawn;
    size_t kept = 0;
    for (size_t idx = 0; idx < now->count; idx += 1) {
        frame_item_t *item = &now->items[idx];
        item->obj = NULL;
        if (idx < was->count && was->items[idx].obj != NULL && frame_same(was, &was->items[idx], now, item)) {
            item->obj = was->items[idx].obj;
            was->items[idx].obj = NULL;
            kept += 1;
        }
    }
    for (size_t idx = 0; idx < was->count; idx += 1) {
        if (was->items[idx].obj != NULL) {
            lv_obj_delete(was->items[idx].obj);
            was->items[idx].obj = NULL;
        }
    }
    // The objects kept are in their order; each new one goes in at its own place among them
    for (size_t idx = 0; idx < now->count; idx += 1) {
        frame_item_t *item = &now->items[idx];
        if (item->obj == NULL) {
            item->obj = frame_make(now, item);
            if (item->obj != NULL) {
                lv_obj_move_to_index(item->obj, (int32_t) idx);
            }
        }
    }
    frame_times_now.kept = (uint32_t) kept;
    frame_times_now.made = (uint32_t) (now->count - kept);
    frame_shown = now;
    frame_drawn = was;
    frame_drawn->count = 0;
    frame_drawn->used = 0;
    frame_drawn->full = false;
}


// --- Single pixels ------------------------------------------------------------------------------------------------

static void frame_dots_reset(void) {
    memset(frame_dots, 0, sizeof(frame_dots));
    frame_dots_x0 = DISPLAY_WIDTH;
    frame_dots_y0 = DISPLAY_HEIGHT;
    frame_dots_x1 = -1;
    frame_dots_y1 = -1;
}


static void frame_picture(int x, int y, int w, int h, const uint8_t *bits, int stride, bool lit) {
    size_t row_bytes = (size_t) (w + 7) / 8;
    uint8_t packed[DISPLAY_FRAME_BYTES];
    if (row_bytes * (size_t) h > sizeof(packed)) {
        return;
    }
    for (int r = 0; r < h; r += 1) {
        memcpy(packed + (size_t) r * row_bytes, bits + (size_t) r * (size_t) stride, row_bytes);
    }
    frame_add(FRAME_PICTURE, x, y, w, h, lit, packed, row_bytes * (size_t) h);
}


// The pixels gathered, as a picture of ink and one of the glass, over the box they span
static void frame_dots_close(void) {
    if (frame_dots_x1 < 0) {
        return;
    }
    int x0 = frame_dots_x0 & ~7;
    int w = frame_dots_x1 + 1 - x0;
    int h = frame_dots_y1 + 1 - frame_dots_y0;
    for (int kind = 0; kind < 2; kind += 1) {
        const uint8_t *bits = frame_dots[kind] + frame_dots_y0 * DISPLAY_ROW_BYTES + x0 / 8;
        bool any = false;
        for (int r = 0; r < h && !any; r += 1) {
            for (int b = 0; b < (w + 7) / 8 && !any; b += 1) {
                any = bits[r * DISPLAY_ROW_BYTES + b] != 0;
            }
        }
        if (any) {
            frame_picture(x0, frame_dots_y0, w, h, bits, DISPLAY_ROW_BYTES, kind == 0);
        }
    }
    frame_dots_reset();
}


// --- The calls ----------------------------------------------------------------------------------------------------

static uint32_t frame_ms(void) {
    return (uint32_t) pdTICKS_TO_MS(xTaskGetTickCount());
}


esp_err_t frame_init(void) {
    frame_shown = heap_caps_calloc(1, sizeof(frame_list_t), MALLOC_CAP_SPIRAM);
    frame_drawn = heap_caps_calloc(1, sizeof(frame_list_t), MALLOC_CAP_SPIRAM);
    frame_lock = xSemaphoreCreateMutex();
    lv_init();
    lv_tick_set_cb(frame_ms);
    frame_display = mini12864_lvgl_create();
    if (frame_shown == NULL || frame_drawn == NULL || frame_lock == NULL || frame_display == NULL) {
        return ESP_ERR_NO_MEM;
    }
    lv_display_add_event_cb(frame_display, frame_display_event, LV_EVENT_ALL, NULL);
    frame_screen = lv_display_get_screen_active(frame_display);
    lv_obj_remove_style_all(frame_screen);
    lv_obj_set_style_bg_color(frame_screen, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(frame_screen, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(frame_screen, false);
    frame_layer = lv_obj_create(frame_screen);
    lv_obj_remove_style_all(frame_layer);
    lv_obj_set_pos(frame_layer, 0, 0);
    lv_obj_set_size(frame_layer, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    lv_obj_set_scrollable(frame_layer, false);
    frame_dots_reset();
    return ESP_OK;
}


void frame_clear(void) {
    frame_cleared_at = esp_timer_get_time();
    // A screen of the frame's own: the menu's view is hidden until a page draws it again (pages.c)
    menu_view_hide();
    frame_dots_reset();
    frame_drawn->count = 0;
    frame_drawn->used = 0;
    frame_drawn->full = false;
}


void frame_set(int x, int y, bool lit) {
    if (x < 0 || x >= DISPLAY_WIDTH || y < 0 || y >= DISPLAY_HEIGHT) {
        return;
    }
    size_t at = (size_t) y * DISPLAY_ROW_BYTES + (size_t) x / 8;
    uint8_t bit = (uint8_t) (0x80u >> (x % 8));
    frame_dots[lit ? 0 : 1][at] |= bit;
    frame_dots[lit ? 1 : 0][at] &= (uint8_t) ~bit;
    frame_dots_x0 = x < frame_dots_x0 ? x : frame_dots_x0;
    frame_dots_y0 = y < frame_dots_y0 ? y : frame_dots_y0;
    frame_dots_x1 = x > frame_dots_x1 ? x : frame_dots_x1;
    frame_dots_y1 = y > frame_dots_y1 ? y : frame_dots_y1;
}


void frame_rect(int x, int y, int w, int h, bool lit) {
    frame_dots_close();
    if (w > 0 && h > 0) {
        frame_add(FRAME_RECT, x, y, w, h, lit, NULL, 0);
    }
}


void frame_outline(int x, int y, int w, int h) {
    frame_dots_close();
    if (w > 0 && h > 0) {
        frame_add(FRAME_OUTLINE, x, y, w, h, true, NULL, 0);
    }
}


void frame_grey(int x, int y, int w, int h, const uint8_t *pixels) {
    frame_dots_close();
    frame_add(FRAME_GREY, x, y, w, h, true, pixels, (size_t) w * (size_t) h);
}


void frame_bits(int x, int y, int w, int h, const uint8_t *bits) {
    frame_dots_close();
    frame_picture(x, y, w, h, bits, (w + 7) / 8, true);
}


// UTF-8 of code points, as LVGL's label takes it
static size_t frame_utf8(const uint32_t *codes, size_t n, char *out, size_t size) {
    size_t o = 0;
    for (size_t idx = 0; idx < n; idx += 1) {
        uint32_t c = codes[idx];
        uint8_t bytes[4];
        size_t len;
        if (c < 0x80) {
            bytes[0] = (uint8_t) c;
            len = 1;
        }
        else if (c < 0x800) {
            bytes[0] = (uint8_t) (0xc0 | (c >> 6));
            bytes[1] = (uint8_t) (0x80 | (c & 0x3f));
            len = 2;
        }
        else if (c < 0x10000) {
            bytes[0] = (uint8_t) (0xe0 | (c >> 12));
            bytes[1] = (uint8_t) (0x80 | ((c >> 6) & 0x3f));
            bytes[2] = (uint8_t) (0x80 | (c & 0x3f));
            len = 3;
        }
        else {
            bytes[0] = (uint8_t) (0xf0 | (c >> 18));
            bytes[1] = (uint8_t) (0x80 | ((c >> 12) & 0x3f));
            bytes[2] = (uint8_t) (0x80 | ((c >> 6) & 0x3f));
            bytes[3] = (uint8_t) (0x80 | (c & 0x3f));
            len = 4;
        }
        if (o + len > size) {
            break;
        }
        memcpy(out + o, bytes, len);
        o += len;
    }
    return o;
}


void frame_text(const font_t *font, int x, int base, const uint32_t *codes, size_t n, bool lit, bool bold) {
    frame_dots_close();
    if (n == 0) {
        return;
    }
    char utf8[FRAME_TEXT_MAX];
    size_t len = frame_utf8(codes, n, utf8, sizeof(utf8));
    frame_item_t *item = frame_add(FRAME_TEXT, x, base, 0, 0, lit, utf8, len);
    if (item != NULL) {
        item->font = font;
        item->bold = bold;
    }
}


static void frame_present_lvgl(const char *what, bool bright) {
    frame_dots_close();
    xSemaphoreTake(frame_lock, portMAX_DELAY);
    frame_commit();
    int64_t committed = esp_timer_get_time();
    if (bright != frame_shown_bright) {
        // The glass's way changes with the picture: presented even if no object changed
        mini12864_lvgl_redraw();
    }
    mini12864_set_negative(!bright);
    mini12864_lvgl_set_flags(MINI12864_MOTION);
    mini12864_lvgl_present_us();
    lv_refr_now(frame_display);
    int64_t drawn = esp_timer_get_time();
    frame_times_now.build_us = (uint32_t) (committed - frame_cleared_at);
    frame_times_now.draw_us = (uint32_t) (drawn - committed) - mini12864_lvgl_present_us();
    frame_times_now.build_us_max = frame_times_now.build_us > frame_times_now.build_us_max ? frame_times_now.build_us
                                                                                          : frame_times_now.build_us_max;
    frame_times_now.draw_us_max = frame_times_now.draw_us > frame_times_now.draw_us_max ? frame_times_now.draw_us
                                                                                       : frame_times_now.draw_us_max;
    frame_times_now.screens += 1;
    frame_times_now.dsc_calls = frame_dsc_calls;
    frame_times_now.bitmap_calls = frame_bitmap_calls;
    frame_times_now.bitmap_us = frame_bitmap_us;
    frame_times_now.layout_us = frame_layout_us;
    frame_times_now.render_us = frame_render_us;
    frame_times_now.areas = frame_areas;
    frame_areas = 0;
    frame_dsc_calls = 0;
    frame_bitmap_calls = 0;
    frame_bitmap_us = 0;
    strlcpy(frame_what, what, sizeof(frame_what));
    frame_shown_bright = bright;
    xSemaphoreGive(frame_lock);
}


void frame_flush(const char *what) {
    frame_present_lvgl(what, frame_bright);
}


void frame_present(const char *what, unsigned flags) {
    xSemaphoreTake(frame_lock, portMAX_DELAY);
    mini12864_set_negative(false);
    mini12864_present(flags);
    strlcpy(frame_what, what, sizeof(frame_what));
    frame_shown_bright = true;
    xSemaphoreGive(frame_lock);
    // Drawn over LVGL's screen: LVGL draws all of its next one
    mini12864_lvgl_redraw();
}


void frame_set_glass(bool bright) {
    frame_bright = bright;
}


bool frame_copy(uint8_t *out, char *what, bool *bright) {
    xSemaphoreTake(frame_lock, portMAX_DELAY);
    mini12864_copy(out, NULL);
    if (what != NULL) {
        memcpy(what, frame_what, FRAME_WHAT_MAX);
    }
    if (bright != NULL) {
        *bright = frame_shown_bright;
    }
    xSemaphoreGive(frame_lock);
    for (size_t idx = 0; idx < MINI12864_PIXELS; idx += 1) {
        if (out[idx] != MINI12864_BLACK && out[idx] != MINI12864_GLASS) {
            return true;
        }
    }
    return false;
}


void frame_to_rows(const uint8_t *pixels, uint8_t *rows) {
    memset(rows, 0, DISPLAY_FRAME_BYTES);
    for (int y = 0; y < DISPLAY_HEIGHT; y += 1) {
        for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
            if (pixels[y * DISPLAY_WIDTH + x] < 128) {
                rows[y * DISPLAY_ROW_BYTES + x / 8] |= (uint8_t) (0x80u >> (x % 8));
            }
        }
    }
}


void frame_lvgl_heap(uint32_t *used_max, uint32_t *free_biggest) {
    lv_mem_monitor_t monitor;
    lv_mem_monitor(&monitor);
    *used_max = monitor.max_used;
    *free_biggest = monitor.free_biggest_size;
}


void frame_times(frame_times_t *times) {
    xSemaphoreTake(frame_lock, portMAX_DELAY);
    *times = frame_times_now;
    xSemaphoreGive(frame_lock);
}


lv_obj_t *frame_lvgl_screen(void) {
    return frame_screen;
}
