#ifndef MINI12864_DRAW_H_
#define MINI12864_DRAW_H_

/*
 * Drawing on the driver's framebuffer (mini12864_framebuffer()), in any grey: 0 black to 255 the glass. Everything is
 * clipped to the panel. Called by the task that draws.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void mini12864_draw_fill(uint8_t grey);

void mini12864_draw_pixel(int x, int y, uint8_t grey);

// A filled rectangle
void mini12864_draw_rect(int x, int y, int w, int h, uint8_t grey);

// A rectangle's outline, a pixel wide
void mini12864_draw_outline(int x, int y, int w, int h, uint8_t grey);

// A line from one end to the other, both drawn
void mini12864_draw_line(int x0, int y0, int x1, int y1, uint8_t grey);

// A filled circle: the pixels within `radius` of the centre
void mini12864_draw_circle(int cx, int cy, int radius, uint8_t grey);

/**
 * A one-bit picture: its set bits drawn in `grey`, the rest left as they are.
 *
 * @param bits rows of (w + 7) / 8 bytes, the leftmost pixel the top bit.
 */
void mini12864_draw_bits(int x, int y, int w, int h, const uint8_t *bits, uint8_t grey);

/**
 * A grey picture: w * h bytes, rows from the top.
 */
void mini12864_draw_grey(int x, int y, int w, int h, const uint8_t *pixels);

#ifdef __cplusplus
}
#endif

#endif  // MINI12864_DRAW_H_
