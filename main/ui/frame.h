#ifndef FRAME_H_
#define FRAME_H_

#include <stdbool.h>
#include <stdint.h>

#include "display.h"

/*
 * The screens' drawing, on the driver's framebuffer (components/mini12864, ADR-003). The pager's screens are one
 * bit: a pixel is ink or the glass, ink drawn black. How the glass shows them is frame_set_glass()'s: bright (ink
 * dark on the lit glass, the whole UI) or negative (ink lit on the dark glass, the idle clock). Only the UI task draws;
 * frame_copy() may be called from any task.
 */

void frame_init(void);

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

#endif  // FRAME_H_
