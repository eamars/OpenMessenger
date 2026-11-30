/*
    A probe, not a feature: can the one-bit panel show grey by frame-rate control? With n steps, a pixel at level k is
    lit in k of every n frames ((f * k + phase) % n < k, an even spread), the frame written at a chosen rate: bars of
    each level, or a picture sent over the console (`greyimg`). Spread, each pixel starts at its own phase, taken from
    an 8 x 8 Bayer matrix so neighbours differ at any n, and a grey area shimmers finely instead of pulsing as one. Run
    by the UI task (the one that draws); the frame it drew before is sent again afterwards.
*/
#include <ctype.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_timer.h"

#include "display.h"
#include "frame.h"
#include "grey_probe.h"

static grey_probe_result_t grey_last;
// A picture's levels (0 to GREY_STEPS_MAX), a byte a pixel, filled by the console (`greyimg`)
static uint8_t grey_image[DISPLAY_HEIGHT][DISPLAY_WIDTH];

static const uint8_t grey_bayer[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42}, {48, 16, 56, 24, 50, 18, 58, 26},
    {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
    {3, 35, 11, 43, 1, 33, 9, 41}, {51, 19, 59, 27, 49, 17, 57, 25},
    {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21},
};


static void grey_build(uint8_t *rows, uint32_t f, int mode, uint32_t steps) {
    bool spread = mode != 0;
    int bar_width = DISPLAY_WIDTH / (int) (steps + 1);
    memset(rows, 0, DISPLAY_FRAME_BYTES);
    for (int y = 0; y < DISPLAY_HEIGHT; y += 1) {
        uint8_t *row = rows + y * DISPLAY_ROW_BYTES;
        for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
            uint32_t k = mode == 2 ? grey_image[y][x] : (uint32_t) (x / bar_width);
            if (k > steps) {
                k = steps;
            }
            uint32_t phase = spread ? grey_bayer[y % 8][x % 8] * steps / 64 : 0;
            if ((f * k + phase) % steps < k) {
                row[x / 8] |= (uint8_t) (0x80u >> (x % 8));
            }
        }
    }
}


void grey_probe_run(uint32_t seconds, uint32_t hz, int mode, uint32_t steps) {
    static uint8_t rows[DISPLAY_FRAME_BYTES];
    int64_t period = 1000000 / (int64_t) hz;
    int64_t start = esp_timer_get_time();
    int64_t end = start + (int64_t) seconds * 1000000;
    int64_t next = start;
    int64_t send_us = 0;
    uint32_t f = 0;
    while (esp_timer_get_time() < end) {
        grey_build(rows, f, mode, steps);
        int64_t before = esp_timer_get_time();
        display_send_pages(rows, DISPLAY_ALL_PAGES);
        send_us += esp_timer_get_time() - before;
        f += 1;
        next += period;
        // At least a tick's sleep a frame, so the lower tasks and the idle task's watchdog are not starved
        int64_t wait = next - esp_timer_get_time();
        TickType_t ticks = wait > 0 ? pdMS_TO_TICKS(wait / 1000) : 0;
        vTaskDelay(ticks > 0 ? ticks : 1);
    }
    int64_t took = esp_timer_get_time() - start;
    grey_last.frames = f;
    grey_last.hz_x10 = (uint32_t) ((int64_t) f * 10000000 / took);
    grey_last.send_us = f > 0 ? (uint32_t) (send_us / f) : 0;
    frame_copy(rows, NULL, NULL);
    display_send_pages(rows, DISPLAY_ALL_PAGES);
}


void grey_probe_last(grey_probe_result_t *result) {
    *result = grey_last;
}


bool grey_probe_set_rows(int first, const char *hex) {
    if (first < 0 || first + GREY_ROWS_A_LINE > DISPLAY_HEIGHT || strlen(hex) != GREY_ROWS_A_LINE * DISPLAY_WIDTH) {
        return false;
    }
    for (int i = 0; i < GREY_ROWS_A_LINE * DISPLAY_WIDTH; i += 1) {
        if (!isxdigit((unsigned char) hex[i])) {
            return false;
        }
    }
    for (int i = 0; i < GREY_ROWS_A_LINE * DISPLAY_WIDTH; i += 1) {
        char c = (char) tolower((unsigned char) hex[i]);
        grey_image[first + i / DISPLAY_WIDTH][i % DISPLAY_WIDTH] = (uint8_t) (c <= '9' ? c - '0' : c - 'a' + 10);
    }
    return true;
}
