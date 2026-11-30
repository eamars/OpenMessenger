/*
    The screens' drawing on the driver's framebuffer (ADR-003). The one-bit screens draw ink as black and the glass
    as the glass; the driver's negative shows the idle clock's ink lit. What a screen says it shows is kept with the
    picture presented, under one lock, so a snap never pairs a picture with another's words.
*/
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "frame.h"
#include "mini12864_draw.h"

static char frame_what[FRAME_WHAT_MAX];
static bool frame_bright = true;
static bool frame_shown_bright = true;
static SemaphoreHandle_t frame_lock;


static uint8_t frame_grey(bool lit) {
    return lit ? MINI12864_BLACK : MINI12864_GLASS;
}


void frame_init(void) {
    frame_lock = xSemaphoreCreateMutex();
}


void frame_clear(void) {
    mini12864_draw_fill(MINI12864_GLASS);
}


void frame_set(int x, int y, bool lit) {
    mini12864_draw_pixel(x, y, frame_grey(lit));
}


void frame_rect(int x, int y, int w, int h, bool lit) {
    mini12864_draw_rect(x, y, w, h, frame_grey(lit));
}


void frame_outline(int x, int y, int w, int h) {
    mini12864_draw_outline(x, y, w, h, MINI12864_BLACK);
}


void frame_bits(int x, int y, int w, int h, const uint8_t *bits) {
    mini12864_draw_bits(x, y, w, h, bits, MINI12864_BLACK);
}


static void frame_present_as(const char *what, unsigned flags, bool bright) {
    xSemaphoreTake(frame_lock, portMAX_DELAY);
    mini12864_set_negative(!bright);
    mini12864_present(flags);
    strlcpy(frame_what, what, sizeof(frame_what));
    frame_shown_bright = bright;
    xSemaphoreGive(frame_lock);
}


void frame_flush(const char *what) {
    frame_present_as(what, MINI12864_MOTION, frame_bright);
}


void frame_present(const char *what, unsigned flags) {
    frame_present_as(what, flags, true);
}


void frame_set_glass(bool bright) {
    frame_bright = bright;
}


bool frame_copy(uint8_t *out, char *what, bool *bright) {
    xSemaphoreTake(frame_lock, portMAX_DELAY);
    mini12864_copy(out, NULL);
    if (what != NULL) {
        memcpy(what, frame_what, FRAME_WHAT_MAX);
    }
    if (bright != NULL) {
        *bright = frame_shown_bright;
    }
    xSemaphoreGive(frame_lock);
    for (size_t idx = 0; idx < MINI12864_PIXELS; idx += 1) {
        if (out[idx] != MINI12864_BLACK && out[idx] != MINI12864_GLASS) {
            return true;
        }
    }
    return false;
}


void frame_to_rows(const uint8_t *pixels, uint8_t *rows) {
    memset(rows, 0, DISPLAY_FRAME_BYTES);
    for (int y = 0; y < DISPLAY_HEIGHT; y += 1) {
        for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
            if (pixels[y * DISPLAY_WIDTH + x] < 128) {
                rows[y * DISPLAY_ROW_BYTES + x / 8] |= (uint8_t) (0x80u >> (x % 8));
            }
        }
    }
}
