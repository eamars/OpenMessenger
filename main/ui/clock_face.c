#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "clock_face.h"
#include "display.h"
#include "font.h"
#include "frame.h"
#include "pages.h"
#include "text.h"

// The digits and the line under them (clock_12864.py)
#define DIGIT_W 24
#define DIGIT_H 45
#define STROKE 5
#define DIGIT_GAP 4
#define COLON_W 12
#define DIGITS_TOP 3
#define UNDER_BASE 60


// A digit's segments: a top, b upper right, c lower right, d bottom, e lower left, f upper left, g middle
static const char *clock_face_segments(char c) {
    static const char *const digits[10] = {"abcdef", "bc", "abdeg", "abcdg", "bcfg", "acdfg", "acdefg", "abc",
                                           "abcdefg", "abcdfg"};
    if (c >= '0' && c <= '9') {
        return digits[c - '0'];
    }
    return c == '-' ? "g" : "";
}


// A seven-segment digit, its top left at (x0, y0): each stroke bevelled at its ends, 1 px clear of the next
static void clock_face_digit(int x0, int y0, char c) {
    const int half = STROKE / 2;
    int left = x0 + half;
    int right = x0 + DIGIT_W - 1 - half;
    int top = y0 + half;
    int mid = y0 + (DIGIT_H - 1) / 2;
    int bottom = y0 + DIGIT_H - 1 - half;
    for (const char *seg = clock_face_segments(c); *seg != '\0'; seg += 1) {
        for (int off = -half; off <= half; off += 1) {
            int a = abs(off);
            if (*seg == 'a' || *seg == 'd' || *seg == 'g') {
                int row = (*seg == 'a' ? top : *seg == 'd' ? bottom : mid) + off;
                frame_rect(left + a + 1, row, right - a - (left + a + 1), 1, true);
            }
            else {
                int col = (*seg == 'b' || *seg == 'c' ? right : left) + off;
                bool upper = *seg == 'b' || *seg == 'f';
                int ya = upper ? top : mid;
                int yb = upper ? mid : bottom;
                frame_rect(col, ya + a + 1, 1, yb - a - (ya + a + 1), true);
            }
        }
    }
}


static void clock_face_time(const char *hhmm) {
    int width = 4 * DIGIT_W + 2 * DIGIT_GAP + COLON_W;
    int x = (DISPLAY_WIDTH - width) / 2;
    int idx = 0;
    for (const char *c = hhmm; *c != '\0' && idx < 4; c += 1) {
        if (*c == ':') {
            continue;
        }
        clock_face_digit(x, DIGITS_TOP, *c);
        x += DIGIT_W + (idx != 1 ? DIGIT_GAP : COLON_W);
        idx += 1;
    }
    int colon_x = (DISPLAY_WIDTH - width) / 2 + 2 * DIGIT_W + DIGIT_GAP + (COLON_W - 4) / 2;
    frame_rect(colon_x, DIGITS_TOP + DIGIT_H / 3 - 2, 4, 4, true);
    frame_rect(colon_x, DIGITS_TOP + 2 * DIGIT_H / 3 - 1, 4, 4, true);
}


static void clock_face_under(const char *date, size_t unread, bool joined, int level) {
    if (level > 0) {
        const int cell = 8;
        const int gap = 2;
        int x = (DISPLAY_WIDTH - (CLOCK_FACE_LEVELS * cell + (CLOCK_FACE_LEVELS - 1) * gap)) / 2;
        for (int idx = 0; idx < CLOCK_FACE_LEVELS; idx += 1) {
            if (idx < level) {
                frame_rect(x, UNDER_BASE - 6, cell, 7, true);
            }
            else {
                frame_outline(x, UNDER_BASE - 6, cell, 7);
            }
            x += cell + gap;
        }
        return;
    }
    int right = DISPLAY_WIDTH - 2;
    if (joined) {
        text_draw_utf8(&font_menu, 2, UNDER_BASE, date, true, false);
        pages_icon_bars(DISPLAY_WIDTH - 12, UNDER_BASE - 7);
        right = DISPLAY_WIDTH - 16;
    }
    else {
        // What matters more than the date: nothing can arrive
        text_draw_utf8(&font_menu, 2, UNDER_BASE, "Not on Wi-Fi", true, false);
    }
    if (unread > 0) {
        char words[16];
        snprintf(words, sizeof(words), "%u new", (unsigned) unread);
        uint32_t codes[16];
        size_t n = text_decode(words, strlen(words), codes, 16);
        int w = text_width(&font_menu_bold, codes, n, false);
        text_draw(&font_menu_bold, right - w, UNDER_BASE, codes, n, true, false, DISPLAY_WIDTH);
    }
}


void clock_face_draw(const char *hhmm, const char *date, size_t unread, bool joined, int level) {
    frame_clear();
    clock_face_time(hhmm);
    clock_face_under(date, unread, joined, level);
}
