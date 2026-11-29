#ifndef FRAME_H_
#define FRAME_H_

#include <stdbool.h>
#include <stdint.h>

#include "display.h"

/*
 * The screen's one frame: rows of DISPLAY_ROW_BYTES, the leftmost pixel the top bit, 1 ink (dark on the glass shown
 * bright, APP_DISPLAY_BRIGHT; light on the negative glass otherwise), as the panel's driver
 * and the console's snap take it. Only the UI task draws; frame_copy() may be called from any task.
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
 * Send the pages drawn since the last flush.
 *
 * @param what what the screen shows, in words (FRAME_WHAT_MAX), kept with the frame so a snap reports both at once.
 */
void frame_flush(const char *what);

/**
 * How the glass shows the frame: bright (the panel's inversion, a 1 dark on the lit glass: the whole UI, ADR-001) or
 * negative (a 1 a lit pixel on the dark glass: the idle clock, ADR-002). Kept with the frame for a copy.
 */
void frame_set_glass(bool bright);

/**
 * A copy of the frame as sent, what it shows and how the glass shows it, for a snap.
 *
 * @param out DISPLAY_FRAME_BYTES.
 * @param what FRAME_WHAT_MAX, or NULL.
 * @param bright the glass bright (frame_set_glass()), or NULL.
 */
void frame_copy(uint8_t *out, char *what, bool *bright);

#endif  // FRAME_H_
