#include <string.h>

#include "display.h"
#include "frame.h"
#include "mini12864_draw.h"
#include "text.h"
#include "utf8.h"

#define TEXT_ELLIPSIS 0x2026u

// Punctuation that never starts a line (pager_12864.py's NO_START)
static const uint32_t text_no_start[] = {
    0xff0c, 0x3002, 0x3001, 0xff01, 0xff1f, 0xff1b, 0xff1a, 0xff09, 0x300b, 0x300d, 0x300f, 0x201d, 0x2019, 0x2026,
    0x2014, ',', '.', '!', '?', ';', ':', ')', ']', '}',
};


// Python's str.isspace() for the code points a message can hold
static bool text_is_space(uint32_t c) {
    return (c >= 0x09 && c <= 0x0d) || (c >= 0x1c && c <= 0x20) || c == 0x85 || c == 0xa0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f ||
           c == 0x3000;
}


// A character that joins a Latin word: below the CJK blocks, not a space, not the CJK punctuation wrap splits at
static bool text_is_word(uint32_t c) {
    return c < 0x2e80 && !text_is_space(c);
}


static bool text_is_no_start(uint32_t c) {
    for (size_t idx = 0; idx < sizeof(text_no_start) / sizeof(text_no_start[0]); idx += 1) {
        if (text_no_start[idx] == c) {
            return true;
        }
    }
    return false;
}


size_t text_decode(const char *utf8, size_t len, uint32_t *out, size_t max) {
    return utf8_decode(utf8, len, out, max);
}


bool text_is_utf8(const char *utf8, size_t len) {
    return utf8_valid(utf8, len);
}


static int text_advance(const font_t *font, uint32_t code, bool bold) {
    font_glyph_t glyph;
    font_glyph(font, code, &glyph);
    return glyph.dx + (bold ? 1 : 0);
}


int text_width(const font_t *font, const uint32_t *codes, size_t n, bool bold) {
    int width = 0;
    for (size_t idx = 0; idx < n; idx += 1) {
        width += text_advance(font, codes[idx], bold);
    }
    return width;
}


// A glyph's pixel: its bit, or for a missing character the box's outline (panel.py's box)
static bool text_bit(const font_glyph_t *glyph, int r, int c) {
    if (glyph->bits == NULL) {
        return r == 0 || r == glyph->h - 1 || c == 0 || c == glyph->w - 1;
    }
    int at = r * glyph->w + c;
    return (glyph->bits[at / 8] >> (7 - at % 8)) & 1;
}


int text_draw(const font_t *font, int x, int base, const uint32_t *codes, size_t n, bool lit, bool bold, int clip) {
    // Every screen clips at the panel's edge, which LVGL does
    (void) clip;
    frame_text(font, x, base, codes, n, lit, bold);
    return text_width(font, codes, n, bold);
}


int text_draw_utf8(const font_t *font, int x, int base, const char *utf8, bool lit, bool bold) {
    uint32_t codes[64];
    size_t n = text_decode(utf8, strlen(utf8), codes, sizeof(codes) / sizeof(codes[0]));
    return text_draw(font, x, base, codes, n, lit, bold, DISPLAY_WIDTH);
}


int text_draw_pixels(const font_t *font, int x, int base, const char *utf8, uint8_t grey) {
    uint32_t codes[64];
    size_t n = text_decode(utf8, strlen(utf8), codes, sizeof(codes) / sizeof(codes[0]));
    int start = x;
    for (size_t idx = 0; idx < n; idx += 1) {
        font_glyph_t glyph;
        font_glyph(font, codes[idx], &glyph);
        int top = base - (glyph.h + glyph.yoff) + 1;
        for (int r = 0; r < glyph.h; r += 1) {
            for (int c = 0; c < glyph.w; c += 1) {
                if (text_bit(&glyph, r, c)) {
                    mini12864_draw_pixel(x + glyph.xoff + c, top + r, grey);
                }
            }
        }
        x += glyph.dx;
    }
    return x - start;
}


static size_t text_rstrip(const uint32_t *codes, size_t start, size_t len) {
    while (len > 0 && text_is_space(codes[start + len - 1])) {
        len -= 1;
    }
    return len;
}


typedef struct {
    text_line_t *lines;
    size_t max;
    size_t count;
} text_lines_t;


static void text_emit(text_lines_t *out, size_t start, size_t len) {
    if (out->count < out->max) {
        out->lines[out->count].start = (uint16_t) start;
        out->lines[out->count].len = (uint16_t) len;
    }
    out->count += 1;
}


// One paragraph, as wrap() in pager_12864.py: the line is always the slice that ends where the next token starts
static void text_wrap_paragraph(const font_t *font, const uint32_t *codes, size_t ps, size_t pe, int width,
                                text_lines_t *out) {
    size_t line_start = ps;
    size_t line_len = 0;
    int line_w = 0;
    size_t t = ps;
    while (t < pe) {
        size_t te = t + 1;
        if (text_is_word(codes[t])) {
            while (te < pe && text_is_word(codes[te])) {
                te += 1;
            }
        }
        int tw = text_width(font, codes + t, te - t, false);
        if (line_w + tw <= width) {
            line_len += te - t;
            line_w += tw;
        }
        else if (te - t == 1 && text_is_space(codes[t])) {
            // A space that does not fit ends the line, and is dropped
            text_emit(out, line_start, line_len);
            line_start = te;
            line_len = 0;
            line_w = 0;
        }
        else if (tw > width) {
            // A word longer than a line, broken at a character
            for (size_t c = t; c < te; c += 1) {
                int cw = text_advance(font, codes[c], false);
                if (line_w + cw > width) {
                    text_emit(out, line_start, line_len);
                    line_start = c;
                    line_len = 0;
                    line_w = 0;
                }
                line_len += 1;
                line_w += cw;
            }
        }
        else if (te - t == 1 && text_is_no_start(codes[t]) && line_len > 0) {
            // Never start a line with it: its character comes along
            size_t last = line_start + line_len - 1;
            text_emit(out, line_start, text_rstrip(codes, line_start, line_len - 1));
            line_start = last;
            line_len = 1 + (te - t);
            line_w = text_width(font, codes + last, line_len, false);
        }
        else {
            text_emit(out, line_start, text_rstrip(codes, line_start, line_len));
            line_start = t;
            line_len = te - t;
            line_w = tw;
        }
        t = te;
    }
    text_emit(out, line_start, text_rstrip(codes, line_start, line_len));
}


size_t text_wrap(const font_t *font, const uint32_t *codes, size_t n, int width, text_line_t *lines,
                 size_t max_lines) {
    text_lines_t out = {.lines = lines, .max = max_lines, .count = 0};
    size_t ps = 0;
    for (size_t idx = 0; idx <= n; idx += 1) {
        if (idx == n || codes[idx] == '\n') {
            text_wrap_paragraph(font, codes, ps, idx, width, &out);
            ps = idx + 1;
        }
    }
    return out.count;
}


size_t text_clip(const font_t *font, const uint32_t *codes, size_t n, int width, bool bold, bool *ellipsis) {
    *ellipsis = false;
    if (text_width(font, codes, n, bold) <= width) {
        return n;
    }
    // The most that fits with the ellipsis: widths only grow with the length, so the longest prefix that fits is the
    // one the mock's loop (dropping a character at a time from the end) stops at
    int ellipsis_w = text_advance(font, TEXT_ELLIPSIS, bold);
    size_t kept = 0;
    int w = 0;
    while (kept < n) {
        int next = text_advance(font, codes[kept], bold);
        if (w + next + ellipsis_w > width) {
            break;
        }
        w += next;
        kept += 1;
    }
    *ellipsis = true;
    return text_rstrip(codes, 0, kept);
}


int text_draw_clipped(const font_t *font, int x, int base, const uint32_t *codes, size_t n, int width, bool lit,
                      bool bold) {
    bool ellipsis;
    size_t kept = text_clip(font, codes, n, width, bold, &ellipsis);
    int advance = text_draw(font, x, base, codes, kept, lit, bold, DISPLAY_WIDTH);
    if (ellipsis) {
        static const uint32_t dots[] = {TEXT_ELLIPSIS};
        advance += text_draw(font, x + advance, base, dots, 1, lit, bold, DISPLAY_WIDTH);
    }
    return advance;
}


int text_clipped_width(const font_t *font, const uint32_t *codes, size_t n, int width, bool bold) {
    bool ellipsis;
    size_t kept = text_clip(font, codes, n, width, bold, &ellipsis);
    static const uint32_t dots[] = {TEXT_ELLIPSIS};
    return text_width(font, codes, kept, bold) + (ellipsis ? text_width(font, dots, 1, bold) : 0);
}
