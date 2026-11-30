#ifndef TEXT_H_
#define TEXT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "font.h"

/*
 * Text on the frame, ported line for line from tools/ui_mock (panel.py's Font and Panel.text, pager_12864.py's wrap
 * and clipped), so the unit draws what the mock-ups draw: measured and wrapped here, drawn by LVGL (frame_text()).
 * Text is handled as code points.
 */

// A message's text is at most 2,000 bytes (ADR-001), so at most 2,000 code points
#define TEXT_MAX_CODES 2048

// A line of wrapped text: a slice of the code points
typedef struct {
    uint16_t start;
    uint16_t len;
} text_line_t;

/**
 * UTF-8 to code points. Bytes that are not UTF-8 become U+FFFD.
 *
 * @return the code points written, at most max.
 */
size_t text_decode(const char *utf8, size_t len, uint32_t *out, size_t max);

/**
 * Whether bytes are UTF-8 (the API refuses a text that is not).
 */
bool text_is_utf8(const char *utf8, size_t len);

/**
 * The advance of a run of code points; bold adds a pixel a glyph (Font.width).
 */
int text_width(const font_t *font, const uint32_t *codes, size_t n, bool bold);

/**
 * A run of code points, its baseline at base (Panel.text).
 *
 * @param lit true to draw ink, false to clear (text on a reversed bar).
 * @param clip nothing drawn from this column on: the panel's edge (DISPLAY_WIDTH), the only one a screen uses.
 * @return its advance.
 */
int text_draw(const font_t *font, int x, int base, const uint32_t *codes, size_t n, bool lit, bool bold, int clip);

/**
 * UTF-8 drawn as text_draw draws it.
 */
int text_draw_utf8(const font_t *font, int x, int base, const char *utf8, bool lit, bool bold);

/**
 * UTF-8 drawn straight into the driver's framebuffer, apart from LVGL, in one grey: the words of a page the driver
 * draws itself (its calibration page).
 *
 * @return its advance.
 */
int text_draw_pixels(const font_t *font, int x, int base, const char *utf8, uint8_t grey);

/**
 * Text wrapped to a width (pager_12864.py's wrap): Latin breaks at spaces, a word longer than a line at a character;
 * Chinese at any character; closing punctuation never starts a line; a newline is kept.
 *
 * @return the lines, at most max_lines written (the count is the whole count).
 */
size_t text_wrap(const font_t *font, const uint32_t *codes, size_t n, int width, text_line_t *lines, size_t max_lines);

/**
 * How much of a text fits a width (pager_12864.py's clipped): all of it, or the most that fits with an ellipsis after
 * it, trailing spaces dropped.
 *
 * @param ellipsis set when an ellipsis follows.
 * @return the code points kept.
 */
size_t text_clip(const font_t *font, const uint32_t *codes, size_t n, int width, bool bold, bool *ellipsis);

/**
 * A clipped text drawn: its kept code points, then the ellipsis when there is one.
 *
 * @return its advance.
 */
int text_draw_clipped(const font_t *font, int x, int base, const uint32_t *codes, size_t n, int width, bool lit,
                      bool bold);

/**
 * The width of a clipped text, as text_draw_clipped draws it.
 */
int text_clipped_width(const font_t *font, const uint32_t *codes, size_t n, int width, bool bold);

#endif  // TEXT_H_
