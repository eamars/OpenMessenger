#ifndef DOOM_FONT_H_
#define DOOM_FONT_H_

#include <stdbool.h>
#include <stdint.h>

/*
 * The HUD's faces (ADR-004): blobs made at build time from fonts/helvB08.bdf and helvR08.bdf by the pager's
 * scripts/bdf2font.py, so the HUD draws the glyphs tools/ui_mock/doom_12864.py draws. ASCII is all Doom says.
 */

typedef struct {
    const uint8_t *index;
    const uint8_t *bitmaps;
    uint32_t count;
    int cap;                // the height of "H" and "0" above the baseline
    int descent;
} doom_font_t;

extern doom_font_t doom_font_digits;    // helvB08: the HUD's numbers
extern doom_font_t doom_font_text;      // helvR08: Doom's messages

/**
 * Read the embedded blobs. False when one is not a blob bdf2font.py made.
 */
bool doom_font_init(void);

/**
 * A line's width in pixels: the sum of its glyphs' advances.
 */
int doom_font_width(const doom_font_t *font, const char *text, int len);

/**
 * A line of text in one grey into a 128 x 64 framebuffer, its baseline at `base`, as panel.py's GreyPanel.text.
 *
 * @return its width.
 */
int doom_font_draw(uint8_t *framebuffer, const doom_font_t *font, int x, int base, const char *text, int len,
                   uint8_t grey);

#endif  // DOOM_FONT_H_
