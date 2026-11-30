#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"

#include "display.h"
#include "figure.h"
#include "font.h"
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


// --- The hello animated (ADR-003, gate 3), as tools/ui_mock/hello_12864.py draws it, in its integer arithmetic ---

#define HELLO_RISE_END 17
#define HELLO_FADE_END 26
#define HELLO_TYPE_END 38
#define HELLO_BREATH_END 53

static uint8_t *views_grey;         // the frame, a byte a pixel (PSRAM)
static uint16_t *views_ink;         // her darkness a pixel, in 1/256 of a grey: 0 to 255 * 256


// Her top row in 1/256 px at frame f: the rise (eased out), the breath, the dip (eased in)
static int views_figure_top(int f, int size) {
    int rest = (DISPLAY_HEIGHT - size) * 256;
    if (f <= HELLO_RISE_END) {
        int p = f * 1024 / HELLO_RISE_END;
        int64_t q = 1024 - p;
        int eased = 1024 - (int) (q * q * q / 1048576);
        return DISPLAY_HEIGHT * 256 - size * 256 * eased / 1024;
    }
    if (f <= HELLO_BREATH_END) {
        int phase = (f - HELLO_RISE_END - 1) % 30;
        return rest - (15 - abs(phase - 15)) * 128 / 15;
    }
    int k = f - HELLO_BREATH_END;
    return rest + 24 * 256 * k * k / 36;
}


// Her pose at frame f: ahead (0), or a blink's frame: closing through the poses, shut for two frames, opening
static int views_pose_at(int f) {
    static const int blinks[] = {31, 46};
    int shut = figure_grey_poses() - 1;
    for (size_t idx = 0; idx < sizeof(blinks) / sizeof(blinks[0]) && shut > 0; idx += 1) {
        int step = f - blinks[idx];
        if (step < 0 || step > 2 * shut - 1) {
            continue;
        }
        // 1, 2 .. shut, shut, shut - 1 .. 1
        return step < shut ? step + 1 : (step == shut ? shut : 2 * shut - step);
    }
    return 0;
}


static int views_bubble_alpha(int f) {
    if (f <= HELLO_RISE_END) {
        return 0;
    }
    if (f >= HELLO_FADE_END) {
        return 256;
    }
    return (f - HELLO_RISE_END) * 256 / (HELLO_FADE_END - HELLO_RISE_END);
}


static void views_grey_blend(int x, int y, int target, int alpha) {
    uint8_t *v = &views_grey[y * DISPLAY_WIDTH + x];
    *v = (uint8_t) ((*v * (256 - alpha) + target * alpha) / 256);
}


// Text in black onto the frame, struck twice for bold, as text_draw places it
static void views_grey_text(const font_t *font, int x, int base, const uint32_t *codes, size_t n, bool bold) {
    for (size_t idx = 0; idx < n; idx += 1) {
        font_glyph_t glyph;
        font_glyph(font, codes[idx], &glyph);
        int top = base - (glyph.h + glyph.yoff) + 1;
        for (int r = 0; r < glyph.h; r += 1) {
            for (int c = 0; c < glyph.w; c += 1) {
                int at = r * glyph.w + c;
                bool on = glyph.bits == NULL ? (r == 0 || r == glyph.h - 1 || c == 0 || c == glyph.w - 1)
                                             : ((glyph.bits[at / 8] >> (7 - at % 8)) & 1);
                for (int dx = 0; on && dx <= (bold ? 1 : 0); dx += 1) {
                    int px = x + glyph.xoff + c + dx;
                    int py = top + r;
                    if (px >= 0 && px < DISPLAY_WIDTH && py >= 0 && py < DISPLAY_HEIGHT) {
                        views_grey[py * DISPLAY_WIDTH + px] = 0;
                    }
                }
            }
        }
        x += glyph.dx + (bold ? 1 : 0);
    }
}


void views_hello_frame(int f) {
    if (views_grey == NULL) {
        views_grey = heap_caps_malloc(DISPLAY_WIDTH * DISPLAY_HEIGHT, MALLOC_CAP_SPIRAM);
        views_ink = heap_caps_malloc(DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t), MALLOC_CAP_SPIRAM);
        if (views_grey == NULL || views_ink == NULL) {
            return;
        }
    }
    memset(views_grey, 255, DISPLAY_WIDTH * DISPLAY_HEIGHT);
    memset(views_ink, 0, DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t));

    // Her: each pixel's darkness (255 less its grey) shared between the two rows its sub-pixel place falls across
    int size = figure_grey_size();
    int top = views_figure_top(f, size);
    const uint8_t *art = figure_grey(views_pose_at(f));
    int left = DISPLAY_WIDTH - size - 2;
    for (int r = 0; r < size; r += 1) {
        int y = top + r * 256;
        int whole = y / 256;
        int part = y % 256;
        for (int c = 0; c < size; c += 1) {
            int dark = 255 - art[r * size + c];
            if (dark == 0) {
                continue;
            }
            if (whole >= 0 && whole < DISPLAY_HEIGHT) {
                views_ink[whole * DISPLAY_WIDTH + left + c] += (uint16_t) (dark * (256 - part));
            }
            if (part != 0 && whole + 1 >= 0 && whole + 1 < DISPLAY_HEIGHT) {
                views_ink[(whole + 1) * DISPLAY_WIDTH + left + c] += (uint16_t) (dark * part);
            }
        }
    }
    for (int at = 0; at < DISPLAY_WIDTH * DISPLAY_HEIGHT; at += 1) {
        if (views_ink[at] != 0) {
            int ink = views_ink[at] < 255 * 256 ? views_ink[at] : 255 * 256;
            views_grey[at] = (uint8_t) (255 - ink / 256);
        }
    }

    // The bubble, faded in over her
    int alpha = views_bubble_alpha(f);
    if (alpha > 0) {
        for (int y = 0; y < BUBBLE_ROWS; y += 1) {
            for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
                if (!views_bubble_at(x, y)) {
                    continue;
                }
                bool edge = !views_bubble_at(x + 1, y) || !views_bubble_at(x - 1, y) || !views_bubble_at(x, y + 1) ||
                            !views_bubble_at(x, y - 1);
                views_grey_blend(x, y, edge ? 0 : 255, alpha);
            }
        }
        static const int strokes[][2] = {{1, 1}, {2, 2}, {5, 0}, {5, 1}};
        for (size_t idx = 0; idx < sizeof(strokes) / sizeof(strokes[0]); idx += 1) {
            views_grey_blend(strokes[idx][0], strokes[idx][1], 0, alpha);
        }
        // The name typed, a character at a time (its ellipsis the last), then the words
        uint32_t name[sizeof(views_bubble_name) / sizeof(views_bubble_name[0]) + 1];
        size_t n = views_bubble_name_n;
        memcpy(name, views_bubble_name, n * sizeof(uint32_t));
        if (views_bubble_ellipsis) {
            name[n++] = 0x2026;
        }
        size_t shown = 0;
        if (f > HELLO_FADE_END) {
            shown = ((size_t) (f - HELLO_FADE_END) * n + (HELLO_TYPE_END - HELLO_FADE_END) - 1) /
                    (HELLO_TYPE_END - HELLO_FADE_END);
            shown = shown < n ? shown : n;
        }
        views_grey_text(&font_body, views_bubble_name_x, views_bubble_cy - 1, name, shown, true);
        if (f > HELLO_TYPE_END) {
            uint32_t words[32];
            size_t words_n = views_utf8(VIEWS_HELLO_WORDS, words, 32);
            views_grey_text(&font_small, views_bubble_words_x, views_bubble_cy + 10, words, words_n, false);
        }
    }
    frame_clear();
    frame_grey(0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT, views_grey);
}
