#ifndef FRAME_H_
#define FRAME_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "lvgl.h"

#include "display.h"
#include "font.h"

/*
 * The screens' drawing, on LVGL through the driver (components/mini12864, ADR-003): each call makes an LVGL object,
 * in the order called, and a flush has LVGL draw them and the driver show them. The pager's screens are one bit: a
 * pixel is ink or the glass, ink drawn black. How the glass shows them is frame_set_glass()'s: bright (ink dark on the
 * lit glass, the whole UI) or negative (ink lit on the dark glass, the idle clock). Only the UI task draws;
 * frame_copy() may be called from any task.
 */

/**
 * LVGL and its display on the driver. After display_init().
 */
esp_err_t frame_init(void);

void frame_clear(void);

// A pixel, ignored outside the panel
void frame_set(int x, int y, bool lit);

// A filled rectangle
void frame_rect(int x, int y, int w, int h, bool lit);

// A rectangle's outline
void frame_outline(int x, int y, int w, int h);

/**
 * A one-bit picture, its rows MSB first in bytes of (w + 7) / 8, lit pixels drawn lit, its top left at (x, y).
 */
void frame_bits(int x, int y, int w, int h, const uint8_t *bits);

/**
 * A run of code points in a font, its baseline at `base`, its left at `x` (text.c's text_draw measures and calls it).
 *
 * @param lit ink; false, the glass (text on a reversed bar).
 * @param bold struck twice, a pixel apart (Panel.text's bold).
 */
void frame_text(const font_t *font, int x, int base, const uint32_t *codes, size_t n, bool lit, bool bold);

/**
 * A picture of grey, w * h bytes, 0 black to 255 the glass, rows from the top (the hello's frames, ADR-003 gate 3).
 */
void frame_grey(int x, int y, int w, int h, const uint8_t *pixels);

// What a screen says it shows, for the console's snap: "list focus=2 first=0" and the like
#define FRAME_WHAT_MAX 96

/**
 * Present what was drawn: the driver shows it from its next refresh, a picture unchanged costs a compare.
 *
 * @param what what the screen shows, in words (FRAME_WHAT_MAX), kept with the picture so a snap reports both at once.
 */
void frame_flush(const char *what);

/**
 * Present a picture of grey drawn straight on the driver's framebuffer (the demos, the calibration page), with what it
 * shows. The glass shown bright.
 *
 * @param flags mini12864_present()'s.
 */
void frame_present(const char *what, unsigned flags);

/**
 * How the glass shows the frame from the next flush: bright (ink dark on the lit glass: the whole UI, ADR-001) or
 * negative (ink lit on the dark glass: the idle clock, ADR-002).
 */
void frame_set_glass(bool bright);

/**
 * The picture as presented, what it shows and how the glass shows it, for a snap.
 *
 * @param out DISPLAY_WIDTH * DISPLAY_HEIGHT bytes, a pixel each, rows from the top: 0 ink (black), 255 the glass, as
 *            drawn (before the negative).
 * @param what FRAME_WHAT_MAX, or NULL.
 * @param bright the glass bright (frame_set_glass()), or NULL.
 * @return true when it has grey (a byte neither 0 nor 255); false, it is one bit.
 */
bool frame_copy(uint8_t *out, char *what, bool *bright);

/**
 * A one-bit picture as rows (DISPLAY_FRAME_BYTES), 1 ink: the snaps' and the PNG's form of a picture with no grey.
 */
void frame_to_rows(const uint8_t *pixels, uint8_t *rows);

/**
 * LVGL's heap: the most it has held, and the most it has free in one piece now.
 */
void frame_lvgl_heap(uint32_t *used_max, uint32_t *free_biggest);

// A screen's times, the last and the longest: its drawing calls and its objects laid against the last screen's (from
// its clear to its flush), and LVGL's drawing of what changed (the driver's present left out); the last screen's
// objects kept and made anew
typedef struct {
    uint32_t build_us;
    uint32_t build_us_max;
    uint32_t draw_us;
    uint32_t draw_us_max;
    uint32_t screens;
    uint32_t kept;
    uint32_t made;
    uint32_t dsc_calls;         // LVGL's asks for a glyph's measures, the last screen
    uint32_t bitmap_calls;      // and for its pixels
    uint32_t bitmap_us;
    uint32_t layout_us;         // LVGL's refresh before it renders
    uint32_t render_us;         // and its rendering, the flush (the present) in it
    uint32_t areas;             // the areas it flushed
} frame_times_t;

void frame_times(frame_times_t *times);

/**
 * LVGL's font for one of ours: the blob as it is, or struck twice (bold). Made once, kept.
 */
const lv_font_t *frame_lv_font(const font_t *source, bool strike);

// LVGL's screen, for the menu's view (pages.c) to put its objects on
lv_obj_t *frame_lvgl_screen(void);

#endif  // FRAME_H_
