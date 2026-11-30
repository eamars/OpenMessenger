/*
    Drawing on the framebuffer, in any grey, clipped to the panel.
*/
#include <stdlib.h>
#include <string.h>

#include "mini12864.h"
#include "mini12864_draw.h"


void mini12864_draw_fill(uint8_t grey) {
    memset(mini12864_framebuffer(), grey, MINI12864_PIXELS);
}


void mini12864_draw_pixel(int x, int y, uint8_t grey) {
    if ((unsigned) x < MINI12864_WIDTH && (unsigned) y < MINI12864_HEIGHT) {
        mini12864_framebuffer()[y * MINI12864_WIDTH + x] = grey;
    }
}


void mini12864_draw_rect(int x, int y, int w, int h, uint8_t grey) {
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > MINI12864_WIDTH ? MINI12864_WIDTH : x + w;
    int y1 = y + h > MINI12864_HEIGHT ? MINI12864_HEIGHT : y + h;
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    uint8_t *pixels = mini12864_framebuffer();
    for (int row = y0; row < y1; row += 1) {
        memset(pixels + row * MINI12864_WIDTH + x0, grey, (size_t) (x1 - x0));
    }
}


void mini12864_draw_outline(int x, int y, int w, int h, uint8_t grey) {
    mini12864_draw_rect(x, y, w, 1, grey);
    mini12864_draw_rect(x, y + h - 1, w, 1, grey);
    mini12864_draw_rect(x, y, 1, h, grey);
    mini12864_draw_rect(x + w - 1, y, 1, h, grey);
}


void mini12864_draw_line(int x0, int y0, int x1, int y1, uint8_t grey) {
    int dx = abs(x1 - x0);
    int dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        mini12864_draw_pixel(x0, y0, grey);
        if (x0 == x1 && y0 == y1) {
            return;
        }
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}


void mini12864_draw_circle(int cx, int cy, int radius, uint8_t grey) {
    for (int y = -radius; y <= radius; y += 1) {
        for (int x = -radius; x <= radius; x += 1) {
            if (x * x + y * y <= radius * radius) {
                mini12864_draw_pixel(cx + x, cy + y, grey);
            }
        }
    }
}


void mini12864_draw_bits(int x, int y, int w, int h, const uint8_t *bits, uint8_t grey) {
    int stride = (w + 7) / 8;
    for (int r = 0; r < h; r += 1) {
        const uint8_t *row = bits + r * stride;
        for (int c = 0; c < w; c += 1) {
            if (row[c / 8] & (0x80u >> (c % 8))) {
                mini12864_draw_pixel(x + c, y + r, grey);
            }
        }
    }
}


void mini12864_draw_grey(int x, int y, int w, int h, const uint8_t *pixels) {
    for (int r = 0; r < h; r += 1) {
        for (int c = 0; c < w; c += 1) {
            mini12864_draw_pixel(x + c, y + r, pixels[r * w + c]);
        }
    }
}
