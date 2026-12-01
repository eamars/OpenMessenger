/*
    The HUD's faces (ADR-004): the pager's font blobs (scripts/bdf2font.py, "OMF1": an index sorted by code point,
    then each glyph's bits row by row, MSB first), read as main/ui/font.c reads them, drawn as tools/ui_mock/panel.py's
    GreyPanel.text draws them.
*/
#include <stdbool.h>
#include <string.h>

#include "esp_log.h"

#include "doom_font.h"

#define TAG "DoomFont"

// An index entry: code (u32), the bitmap's offset (u32), dx, w, h, xoff, yoff, 3 bytes of zero
#define DOOM_FONT_ENTRY 16
#define DOOM_FONT_PANEL_W 128
#define DOOM_FONT_PANEL_H 64

typedef struct {
    const uint8_t *bits;
    int dx, w, h, xoff, yoff;
} doom_glyph_t;

extern const uint8_t doom_font_digits_start[] asm("_binary_font_hud_digits_bin_start");
extern const uint8_t doom_font_text_start[] asm("_binary_font_hud_text_bin_start");

doom_font_t doom_font_digits;
doom_font_t doom_font_text;


static uint32_t doom_font_u32(const uint8_t *at) {
    return (uint32_t) at[0] | ((uint32_t) at[1] << 8) | ((uint32_t) at[2] << 16) | ((uint32_t) at[3] << 24);
}


static bool doom_font_glyph(const doom_font_t *font, uint32_t code, doom_glyph_t *glyph) {
    uint32_t lo = 0;
    uint32_t hi = font->count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        const uint8_t *entry = font->index + (size_t) mid * DOOM_FONT_ENTRY;
        uint32_t at = doom_font_u32(entry);
        if (at == code) {
            glyph->bits = font->bitmaps + doom_font_u32(entry + 4);
            glyph->dx = entry[8];
            glyph->w = entry[9];
            glyph->h = entry[10];
            glyph->xoff = (int8_t) entry[11];
            glyph->yoff = (int8_t) entry[12];
            return true;
        }
        if (at < code) {
            lo = mid + 1;
        }
        else {
            hi = mid;
        }
    }
    return false;
}


static bool doom_font_open(doom_font_t *font, const uint8_t *blob, const char *name) {
    if (memcmp(blob, "OMF1", 4) != 0) {
        ESP_LOGE(TAG, "%s: not a font blob", name);
        return false;
    }
    font->count = doom_font_u32(blob + 4);
    font->index = blob + 8;
    font->bitmaps = font->index + (size_t) font->count * DOOM_FONT_ENTRY;
    // As panel.py's Font: the cap from "H" and "0", the descent the deepest of the printable ASCII
    font->cap = 0;
    font->descent = 0;
    doom_glyph_t glyph;
    for (const char *c = "H0"; *c != '\0'; c++) {
        if (doom_font_glyph(font, (uint8_t) *c, &glyph) && glyph.h + glyph.yoff > font->cap) {
            font->cap = glyph.h + glyph.yoff;
        }
    }
    for (uint32_t code = 32; code < 127; code++) {
        if (doom_font_glyph(font, code, &glyph) && -glyph.yoff > font->descent) {
            font->descent = -glyph.yoff;
        }
    }
    return font->cap > 0;
}


bool doom_font_init(void) {
    return doom_font_open(&doom_font_digits, doom_font_digits_start, "helvB08") &&
           doom_font_open(&doom_font_text, doom_font_text_start, "helvR08");
}


int doom_font_width(const doom_font_t *font, const char *text, int len) {
    int width = 0;
    doom_glyph_t glyph;
    for (int i = 0; i < len; i++) {
        if (doom_font_glyph(font, (uint8_t) text[i], &glyph)) {
            width += glyph.dx;
        }
    }
    return width;
}


int doom_font_draw(uint8_t *framebuffer, const doom_font_t *font, int x, int base, const char *text, int len,
                   uint8_t grey) {
    int start = x;
    doom_glyph_t glyph;
    for (int i = 0; i < len; i++) {
        if (!doom_font_glyph(font, (uint8_t) text[i], &glyph)) {
            continue;
        }
        int top = base - (glyph.h + glyph.yoff) + 1;
        for (int r = 0; r < glyph.h; r++) {
            for (int c = 0; c < glyph.w; c++) {
                int bit = r * glyph.w + c;
                if (!((glyph.bits[bit >> 3] >> (7 - (bit & 7))) & 1)) {
                    continue;
                }
                int px = x + glyph.xoff + c;
                int py = top + r;
                if (px >= 0 && px < DOOM_FONT_PANEL_W && py >= 0 && py < DOOM_FONT_PANEL_H) {
                    framebuffer[py * DOOM_FONT_PANEL_W + px] = grey;
                }
            }
        }
        x += glyph.dx;
    }
    return x - start;
}
