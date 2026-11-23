#include <math.h>
#include <stdio.h>
#include <string.h>

#include "display.h"
#include "figure.h"
#include "font.h"
#include "qrcode.h"
#include "frame.h"
#include "views.h"

// The grid (pager_12864.py)
#define BAND_BASE 8
#define RULE_Y 11
#define CONTENT_TOP 12
#define BAR_X (DISPLAY_WIDTH - 3)       // the scroll bar's thumb: x 125 to 127, its track at 126
#define TEXT_RIGHT (BAR_X - 2)          // content keeps 2 px from the bar
#define NAME_MAX_W 44                   // a list row's sender, before its preview

// The hello's bubble (pager_12864.py's hello_view, after OpenTrickler's)
#define BUBBLE_N 2.5
#define BUBBLE_NAME_MAX_W 104
#define BUBBLE_ROWS 44                  // the bubble and its tail end above row 43

int views_lines;
static int views_line_h;
static int views_ascent;

// The title's Wi-Fi mark (full bars while joined)
static const char *const views_bars[] = {"      ##", "      ##", "   ## ##", "   ## ##", "## ## ##", "## ## ##"};

// The bubble worked out for the hello's name: its shape, row by row, and its words' places
static uint8_t views_bubble[BUBBLE_ROWS][DISPLAY_ROW_BYTES];
static uint32_t views_bubble_name[40];
static size_t views_bubble_name_n;
static bool views_bubble_ellipsis;
static int views_bubble_name_x;
static int views_bubble_words_x;
static int views_bubble_cy;


// Python's round(): half to even, which rint() is in the default rounding mode
static int views_round(double value) {
    return (int) rint(value);
}


static int views_top(const font_t *font, uint32_t code) {
    font_glyph_t glyph;
    font_glyph(font, code, &glyph);
    return glyph.h + glyph.yoff;
}


static int views_bottom(const font_t *font, uint32_t code) {
    font_glyph_t glyph;
    font_glyph(font, code, &glyph);
    return glyph.yoff;
}


esp_err_t views_init(void) {
    // Faces: the body's whole height from the top of 中 and H to the foot of g, y and 中, then 1 px between lines
    int top = views_top(&font_body, 0x4e2d);
    int h_top = views_top(&font_body, 'H');
    top = h_top > top ? h_top : top;
    int bottom = views_bottom(&font_body, 'g');
    const uint32_t lows[] = {'y', 0x4e2d};
    for (size_t idx = 0; idx < 2; idx += 1) {
        int low = views_bottom(&font_body, lows[idx]);
        bottom = low < bottom ? low : bottom;
    }
    views_line_h = top - bottom + 1;
    views_ascent = top;
    views_lines = (DISPLAY_HEIGHT - CONTENT_TOP) / views_line_h;
    return views_lines > 0 ? ESP_OK : ESP_ERR_INVALID_STATE;
}


static void views_icon(int x, int y, const char *const *art, size_t rows, bool lit) {
    for (size_t r = 0; r < rows; r += 1) {
        for (size_t c = 0; art[r][c] != '\0'; c += 1) {
            if (art[r][c] == '#') {
                frame_set(x + (int) c, y + (int) r, lit);
            }
        }
    }
}


static size_t views_utf8(const char *utf8, uint32_t *codes, size_t max) {
    return text_decode(utf8, strlen(utf8), codes, max);
}


// The title band: its words at the left in bold, a short text at the right, the Wi-Fi mark, the rule under it. In
// reverse when focused: the list's title, which opens Settings (the owner, 2026-11-23)
static void views_band_focused(const uint32_t *left, size_t left_n, const char *right_text, bool wifi, int rule_px,
                               bool focused) {
    bool lit = !focused;
    if (focused) {
        frame_rect(0, 0, DISPLAY_WIDTH, RULE_Y, true);
    }
    int right = DISPLAY_WIDTH - 1;
    if (wifi) {
        views_icon(DISPLAY_WIDTH - 8, 2, views_bars, sizeof(views_bars) / sizeof(views_bars[0]), lit);
        right = DISPLAY_WIDTH - 11;
    }
    if (right_text != NULL && right_text[0] != '\0') {
        uint32_t codes[32];
        size_t n = views_utf8(right_text, codes, 32);
        int w = text_width(&font_small, codes, n, false);
        text_draw(&font_small, right - w, BAND_BASE, codes, n, lit, false, DISPLAY_WIDTH);
        right -= w + 4;
    }
    text_draw_clipped(&font_small, 1, BAND_BASE, left, left_n, right - 1, lit, true);
    frame_rect(0, RULE_Y, rule_px, 1, true);
}


static void views_band(const uint32_t *left, size_t left_n, const char *right_text, bool wifi, int rule_px) {
    views_band_focused(left, left_n, right_text, wifi, rule_px, false);
}


static void views_scroll_bar(size_t first, size_t shown, size_t total) {
    if (total <= shown) {
        return;
    }
    int top = CONTENT_TOP + 1;
    int height = DISPLAY_HEIGHT - CONTENT_TOP - 1;
    frame_rect(BAR_X + 1, top, 1, height, true);
    int thumb_h = views_round((double) (height * (int) shown) / (double) total);
    thumb_h = thumb_h > 4 ? thumb_h : 4;
    int thumb_top = top + views_round((double) ((height - thumb_h) * (int) first) / (double) (total - shown));
    frame_rect(BAR_X, thumb_top, 3, thumb_h, true);
}


void views_read(const uint32_t *from, size_t from_n, const char *time, const uint32_t *text,
                const text_line_t *lines, size_t line_count, size_t first, int rule_px, bool joined) {
    frame_clear();
    views_band(from, from_n, time, joined, rule_px);
    for (size_t idx = 0; idx < (size_t) views_lines && first + idx < line_count; idx += 1) {
        const text_line_t *line = &lines[first + idx];
        int base = CONTENT_TOP + (int) idx * views_line_h + views_ascent;
        text_draw(&font_body, 1, base, text + line->start, line->len, true, false, DISPLAY_WIDTH);
    }
    views_scroll_bar(first, (size_t) views_lines, line_count);
}


// UTF-8 drawn with its right edge at `right` (Panel.text's align "right"), clipped to `width` with an ellipsis
static int views_right(const font_t *font, int right, int base, const char *utf8, int width, bool lit, bool bold) {
    uint32_t codes[64];
    size_t n = views_utf8(utf8, codes, 64);
    int w = text_clipped_width(font, codes, n, width, bold);
    text_draw_clipped(font, right - w, base, codes, n, width, lit, bold);
    return w;
}


// UTF-8 centred on the panel (Panel.text's align "center"), clipped to `width`
static void views_centre_clipped(const font_t *font, int base, const char *utf8, int width) {
    uint32_t codes[64];
    size_t n = views_utf8(utf8, codes, 64);
    int w = text_clipped_width(font, codes, n, width, false);
    text_draw_clipped(font, (DISPLAY_WIDTH - w) / 2, base, codes, n, width, true, false);
}


static void views_centre(const font_t *font, int base, const char *utf8) {
    views_centre_clipped(font, base, utf8, DISPLAY_WIDTH * 4);
}


void views_list(const views_row_t *rows, size_t shown, size_t first, size_t focus, size_t count, size_t unread,
                bool joined) {
    frame_clear();
    uint32_t title[16];
    size_t title_n = views_utf8("Messages", title, 16);
    char new_count[16];
    snprintf(new_count, sizeof(new_count), "%u new", (unsigned) unread);
    views_band_focused(title, title_n, new_count, joined, DISPLAY_WIDTH, focus == VIEWS_TITLE);
    for (size_t idx = 0; idx < shown; idx += 1) {
        int top = CONTENT_TOP + (int) idx * views_line_h;
        int base = top + views_ascent;
        bool focused = first + idx == focus;
        if (focused) {
            frame_rect(0, top, TEXT_RIGHT + 1, views_line_h, true);
        }
        bool lit = !focused;
        const views_row_t *row = &rows[idx];
        if (row->unread) {
            frame_rect(1, top + 4, 3, 5, lit);
        }
        int x = 6;
        x += text_draw_clipped(&font_body, x, base, row->from, row->from_n, NAME_MAX_W, lit, true) + 4;
        text_draw_clipped(&font_body, x, base, row->text, row->text_n, TEXT_RIGHT - x, lit, false);
    }
    views_scroll_bar(first, (size_t) views_lines, count);
}


// The row at the bottom in reverse, its words dark: the one thing to do on the screen
static void views_bottom_row(const char *label, bool more) {
    int top = CONTENT_TOP + 3 * views_line_h;
    frame_rect(0, top, DISPLAY_WIDTH, views_line_h, true);
    text_draw_utf8(&font_body, more ? 6 : 1, top + views_ascent, label, false, false);
    if (more) {
        views_right(&font_body, DISPLAY_WIDTH - 3, top + views_ascent, ">", DISPLAY_WIDTH, false, false);
    }
}


void views_empty(const char *host, bool joined) {
    frame_clear();
    uint32_t title[16];
    size_t title_n = views_utf8("Messages", title, 16);
    views_band_focused(title, title_n, "", joined, DISPLAY_WIDTH, true);
    views_centre(&font_body, CONTENT_TOP + views_ascent, "No messages yet");
    const char *words[2] = {"Agents post to", host};
    if (!joined) {
        words[0] = "Not on Wi-Fi:";
        words[1] = "can't receive";
    }
    for (int idx = 0; idx < 2; idx += 1) {
        views_centre(&font_small, CONTENT_TOP + views_line_h + 9 + idx * 11, words[idx]);
    }
}


void views_settings(const char *network, const char *host, const char *address, bool joined) {
    frame_clear();
    uint32_t title[16];
    size_t title_n = views_utf8("< Settings", title, 16);
    views_band(title, title_n, "", joined, DISPLAY_WIDTH);
    const char *keys[3] = {"Network", "Name", "Address"};
    const char *values[3] = {network[0] ? network : "-", host, address[0] ? address : "-"};
    for (int idx = 0; idx < 3; idx += 1) {
        int base = CONTENT_TOP + idx * views_line_h + views_ascent;
        int key_w = text_draw_utf8(&font_small, 1, base, keys[idx], true, false);
        views_right(&font_body, DISPLAY_WIDTH - 2, base, values[idx], DISPLAY_WIDTH - 2 - (1 + key_w + 4), true,
                    false);
    }
    views_bottom_row("Set up Wi-Fi again", false);
}


void views_confirm(const char *network, bool joined, bool focus_setup) {
    frame_clear();
    uint32_t title[16];
    size_t title_n = views_utf8("Set up again?", title, 16);
    views_band(title, title_n, "", joined, DISPLAY_WIDTH);
    char leaves[48] = "Forgets the network";
    if (network[0] != '\0') {
        snprintf(leaves, sizeof(leaves), "Leaves %s", network);
    }
    views_centre_clipped(&font_small, CONTENT_TOP + 12, leaves, DISPLAY_WIDTH - 4);
    views_centre(&font_small, CONTENT_TOP + 12 + 11, "and waits for the app");
    int top = CONTENT_TOP + 3 * views_line_h;
    int half = DISPLAY_WIDTH / 2;
    const char *labels[2] = {"Cancel", "Set up"};
    for (int idx = 0; idx < 2; idx += 1) {
        bool focused = (idx == 1) == focus_setup;
        int x0 = idx * half;
        if (focused) {
            frame_rect(x0, top, half, views_line_h, true);
        }
        uint32_t codes[16];
        size_t n = views_utf8(labels[idx], codes, 16);
        int w = text_width(&font_body, codes, n, false);
        text_draw(&font_body, x0 + (half - w) / 2, top + views_ascent, codes, n, !focused, false, DISPLAY_WIDTH);
    }
}


// The QR code's place (pager_12864.py's QR_X, QR_Y): one pixel a module, four modules of lit glass around it
#define VIEWS_QR_X 4
#define VIEWS_QR_Y 16
#define VIEWS_QR_TEXT_X 42
#define VIEWS_QR_VERSION_MAX 4          // 33 x 33: the set-up's 69 bytes at the lowest correction
static bool views_qr_drawn;


static void views_qr_draw(esp_qrcode_handle_t code) {
    int size = esp_qrcode_get_size(code);
    for (int y = 0; y < size; y += 1) {
        for (int x = 0; x < size; x += 1) {
            if (esp_qrcode_get_module(code, x, y)) {
                frame_set(VIEWS_QR_X + x, VIEWS_QR_Y + y, true);
            }
        }
    }
    views_qr_drawn = true;
}


bool views_setup(const char *setup_name, const char *pop, bool failed) {
    frame_clear();
    uint32_t title[16];
    size_t title_n = views_utf8("Set up Wi-Fi", title, 16);
    views_band(title, title_n, failed ? "failed" : "", false, DISPLAY_WIDTH);

    // The trial (ADR-001, the owner, 2026-11-23): the app's QR code at the left, the steps narrower beside it. The
    // payload as Espressif's examples print it for the ESP provisioning apps
    char payload[128];
    snprintf(payload, sizeof(payload), "{\"ver\":\"v1\",\"name\":\"%s\",\"pop\":\"%s\",\"transport\":\"softap\"}",
             setup_name, pop);
    esp_qrcode_config_t config = {
        .display_func = views_qr_draw,
        .max_qrcode_version = VIEWS_QR_VERSION_MAX,
        .qrcode_ecc_level = ESP_QRCODE_ECC_LOW,
    };
    views_qr_drawn = false;
    if (esp_qrcode_generate(&config, payload) == ESP_OK && views_qr_drawn) {
        const char *keys[3] = {"Join", "App", "PoP"};
        const char *values[3] = {setup_name, "SoftAP Prov", pop};
        for (int idx = 0; idx < 3; idx += 1) {
            int base = CONTENT_TOP + idx * views_line_h + views_ascent + 2;
            text_draw_utf8(&font_small, VIEWS_QR_TEXT_X, base, keys[idx], true, false);
            views_right(&font_small, DISPLAY_WIDTH - 2, base, values[idx], DISPLAY_WIDTH * 4, true, idx != 1);
        }
        text_draw_utf8(&font_small, VIEWS_QR_TEXT_X, CONTENT_TOP + 3 * views_line_h + views_ascent + 1,
                       "or scan the code", true, false);
        return true;
    }
    // No code: the text alone, as before the trial
    frame_clear();
    views_band(title, title_n, failed ? "failed" : "", false, DISPLAY_WIDTH);
    const char *keys[3] = {"1 Join", "2 App", "3 PoP"};
    const char *values[3] = {setup_name, "ESP SoftAP Prov", pop};
    for (int idx = 0; idx < 3; idx += 1) {
        int base = CONTENT_TOP + idx * views_line_h + views_ascent + 2;
        text_draw_utf8(&font_small, 1, base, keys[idx], true, false);
        const font_t *font = idx == 1 ? &font_small : &font_body;
        views_right(font, DISPLAY_WIDTH - 2, base, values[idx], DISPLAY_WIDTH * 4, true, idx != 1);
    }
    return false;
}


static bool views_bubble_at(int x, int y) {
    if (x < 0 || x >= DISPLAY_WIDTH || y < 0 || y >= BUBBLE_ROWS) {
        return false;
    }
    return (views_bubble[y][x / 8] >> (7 - x % 8)) & 1;
}


void views_hello_bubble(const uint32_t *from, size_t from_n) {
    // The name as it fits the bubble
    size_t kept = text_clip(&font_body, from, from_n, BUBBLE_NAME_MAX_W, true, &views_bubble_ellipsis);
    if (kept > sizeof(views_bubble_name) / sizeof(views_bubble_name[0])) {
        kept = sizeof(views_bubble_name) / sizeof(views_bubble_name[0]);
    }
    memcpy(views_bubble_name, from, kept * sizeof(uint32_t));
    views_bubble_name_n = kept;
    int name_w = text_clipped_width(&font_body, from, from_n, BUBBLE_NAME_MAX_W, true);
    uint32_t words[32];
    size_t words_n = views_utf8(VIEWS_HELLO_WORDS, words, 32);
    int words_w = text_width(&font_small, words, words_n, false);

    // The oval as small as holds the two lines, its tail from its lower right to a tip on her, in doubles as the mock
    double tw = (double) (name_w > words_w ? name_w : words_w) / 2.0 + 2.0;
    const double th = 12.0;
    const double cy = 17.0;
    const double b = 16.0;
    double a = tw / pow(1.0 - pow(th / b, BUBBLE_N), 1.0 / BUBBLE_N) + 3.0;
    double a_max = (double) (DISPLAY_WIDTH - 5) / 2.0;
    a = a < a_max ? a : a_max;
    double cx = 2.0 + a;
    const double k = 0.3;
    double tx = cx + k * a;
    double ty = cy + b * pow(1.0 - pow(k, BUBBLE_N), 1.0 / BUBBLE_N) - 3.0;
    double tip_x = tx + 8.0 > 86.0 ? tx + 8.0 : 86.0;
    const double tip_y = 42.0;

    memset(views_bubble, 0, sizeof(views_bubble));
    for (int y = 0; y < BUBBLE_ROWS; y += 1) {
        double dy = pow(fabs(((double) y - cy) / b), BUBBLE_N);
        for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
            bool in = false;
            if (dy <= 1.0) {
                in = pow(fabs(((double) x - cx) / a), BUBBLE_N) + dy <= 1.0;
            }
            if (!in && ty <= (double) y && (double) y <= tip_y) {
                double f = ((double) y - ty) / (tip_y - ty);
                double lo = tx - 4.0 + (tip_x - (tx - 4.0)) * f;
                double hi = tx + 4.0 + (tip_x - (tx + 4.0)) * f;
                in = lo <= (double) x && (double) x <= hi;
            }
            if (in) {
                views_bubble[y][x / 8] |= (uint8_t) (0x80u >> (x % 8));
            }
        }
    }
    views_bubble_name_x = views_round(cx - (double) name_w / 2.0);
    views_bubble_words_x = views_round(cx - (double) words_w / 2.0);
    views_bubble_cy = (int) cy;
}


void views_hello(int top, int pose, bool words) {
    frame_clear();
    frame_bits(DISPLAY_WIDTH - FIGURE_SIZE - 2, top, FIGURE_SIZE, FIGURE_SIZE, figure_pose((figure_pose_t) pose));
    if (!words) {
        return;
    }
    // The bubble over her: its edge drawn, its inside cleared
    for (int y = 0; y < BUBBLE_ROWS; y += 1) {
        for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
            if (!views_bubble_at(x, y)) {
                continue;
            }
            bool edge = !views_bubble_at(x + 1, y) || !views_bubble_at(x - 1, y) || !views_bubble_at(x, y + 1) ||
                        !views_bubble_at(x, y - 1);
            frame_set(x, y, edge);
        }
    }
    // Two strokes of surprise at its corner
    static const int strokes[][2] = {{1, 1}, {2, 2}, {5, 0}, {5, 1}};
    for (size_t idx = 0; idx < sizeof(strokes) / sizeof(strokes[0]); idx += 1) {
        frame_set(strokes[idx][0], strokes[idx][1], true);
    }
    int x = views_bubble_name_x;
    x += text_draw(&font_body, x, views_bubble_cy - 1, views_bubble_name, views_bubble_name_n, true, true,
                   DISPLAY_WIDTH);
    if (views_bubble_ellipsis) {
        static const uint32_t dots[] = {0x2026};
        text_draw(&font_body, x, views_bubble_cy - 1, dots, 1, true, true, DISPLAY_WIDTH);
    }
    text_draw_utf8(&font_small, views_bubble_words_x, views_bubble_cy + 10, VIEWS_HELLO_WORDS, true, false);
}
