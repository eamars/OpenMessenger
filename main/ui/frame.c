#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "frame.h"

// What is drawn, and what was last sent: a page is sent when the two differ, so a redraw of the same picture sends
// nothing
static uint8_t frame_rows[DISPLAY_FRAME_BYTES];
static uint8_t frame_sent[DISPLAY_FRAME_BYTES];
static char frame_what[FRAME_WHAT_MAX];
static bool frame_bright = true;
static SemaphoreHandle_t frame_lock;


void frame_init(void) {
    frame_lock = xSemaphoreCreateMutex();
    memset(frame_rows, 0, sizeof(frame_rows));
    memset(frame_sent, 0, sizeof(frame_sent));
}


void frame_clear(void) {
    memset(frame_rows, 0, sizeof(frame_rows));
}


void frame_set(int x, int y, bool lit) {
    if (x < 0 || x >= DISPLAY_WIDTH || y < 0 || y >= DISPLAY_HEIGHT) {
        return;
    }
    uint8_t *byte = &frame_rows[y * DISPLAY_ROW_BYTES + x / 8];
    uint8_t bit = (uint8_t) (0x80u >> (x % 8));
    if (lit) {
        *byte |= bit;
    }
    else {
        *byte &= (uint8_t) ~bit;
    }
}


void frame_rect(int x, int y, int w, int h, bool lit) {
    for (int yy = y; yy < y + h; yy += 1) {
        for (int xx = x; xx < x + w; xx += 1) {
            frame_set(xx, yy, lit);
        }
    }
}


void frame_outline(int x, int y, int w, int h) {
    frame_rect(x, y, w, 1, true);
    frame_rect(x, y + h - 1, w, 1, true);
    frame_rect(x, y, 1, h, true);
    frame_rect(x + w - 1, y, 1, h, true);
}


void frame_bits(int x, int y, int w, int h, const uint8_t *bits) {
    int stride = (w + 7) / 8;
    for (int r = 0; r < h; r += 1) {
        for (int c = 0; c < w; c += 1) {
            if (bits[r * stride + c / 8] & (0x80u >> (c % 8))) {
                frame_set(x + c, y + r, true);
            }
        }
    }
}


void frame_flush(const char *what) {
    uint8_t pages = 0;
    for (int page = 0; page < DISPLAY_PAGES; page += 1) {
        size_t at = (size_t) page * 8 * DISPLAY_ROW_BYTES;
        if (memcmp(&frame_rows[at], &frame_sent[at], 8 * DISPLAY_ROW_BYTES) != 0) {
            pages |= (uint8_t) (1u << page);
        }
    }
    if (pages != 0) {
        display_send_pages(frame_rows, pages);
    }
    xSemaphoreTake(frame_lock, portMAX_DELAY);
    if (pages != 0) {
        memcpy(frame_sent, frame_rows, sizeof(frame_sent));
    }
    strlcpy(frame_what, what, sizeof(frame_what));
    xSemaphoreGive(frame_lock);
}


void frame_set_glass(bool bright) {
    display_invert(bright);
    xSemaphoreTake(frame_lock, portMAX_DELAY);
    frame_bright = bright;
    xSemaphoreGive(frame_lock);
}


void frame_copy(uint8_t *out, char *what, bool *bright) {
    xSemaphoreTake(frame_lock, portMAX_DELAY);
    memcpy(out, frame_sent, sizeof(frame_sent));
    if (what != NULL) {
        memcpy(what, frame_what, FRAME_WHAT_MAX);
    }
    if (bright != NULL) {
        *bright = frame_bright;
    }
    xSemaphoreGive(frame_lock);
}
