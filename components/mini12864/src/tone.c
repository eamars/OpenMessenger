/*
    A picture's greys to the panel's levels: the tone curve, then a dither to 8 levels.

    The tone curve is the glass's response, calibrated: the darks of a straight line looked too dark (the probes,
    ADR-003), so a grey's darkness is raised to the gamma before it becomes a share of frames lit.
*/
#include <math.h>
#include <string.h>

#include "mini12864_priv.h"

const uint8_t mini12864_bayer[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42}, {48, 16, 56, 24, 50, 18, 58, 26},
    {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
    {3, 35, 11, 43, 1, 33, 9, 41}, {51, 19, 59, 27, 49, 17, 57, 25},
    {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21},
};


void tone_build(uint16_t *lut, uint16_t gamma_x100, bool negative, bool exact) {
    float gamma = (float) gamma_x100 / 100.0f;
    for (int v = 0; v < 256; v += 1) {
        int bright = negative ? 255 - v : v;
        if (exact) {
            lut[v] = (uint16_t) ((bright * (MINI12864_LEVELS - 1) + 127) / 255 * TONE_SUB);
            continue;
        }
        float dark = (float) (255 - bright) / 255.0f;
        float lit = 1.0f - powf(dark, gamma);
        lut[v] = (uint16_t) (lit * (float) TONE_TOP + 0.5f);
    }
}


// A level is grey when it is neither 0 nor the top
static inline bool tone_is_grey(int level) {
    return (unsigned) (level - 1) < (unsigned) (MINI12864_LEVELS - 2);
}


bool tone_bayer(const uint8_t *pixels, const uint16_t *lut, uint8_t *levels) {
    bool grey = false;
    for (int y = 0; y < MINI12864_HEIGHT; y += 1) {
        const uint8_t *threshold = mini12864_bayer[y & 7];
        const uint8_t *in = pixels + y * MINI12864_WIDTH;
        uint8_t *out = levels + y * MINI12864_WIDTH;
        for (int x = 0; x < MINI12864_WIDTH; x += 1) {
            // At most (448 + 63) / 64 = 7: no clamp
            int level = (lut[in[x]] + threshold[x & 7]) >> 6;
            grey |= tone_is_grey(level);
            out[x] = (uint8_t) level;
        }
    }
    return grey;
}


bool tone_diffuse(const uint8_t *pixels, const uint16_t *lut, uint8_t *levels) {
    // Floyd-Steinberg, left to right; the error of a row and of the next, a column of margin each side
    static int16_t error[2][MINI12864_WIDTH + 2];
    bool grey = false;
    memset(error, 0, sizeof(error));
    for (int y = 0; y < MINI12864_HEIGHT; y += 1) {
        int16_t *here = error[y & 1];
        int16_t *next = error[(y + 1) & 1];
        memset(next, 0, sizeof(error[0]));
        const uint8_t *in = pixels + y * MINI12864_WIDTH;
        uint8_t *out = levels + y * MINI12864_WIDTH;
        for (int x = 0; x < MINI12864_WIDTH; x += 1) {
            int want = lut[in[x]] + here[x + 1];
            int level = (want + TONE_SUB / 2) >> 6;
            level = level < 0 ? 0 : (level > MINI12864_LEVELS - 1 ? MINI12864_LEVELS - 1 : level);
            int err = want - level * TONE_SUB;
            here[x + 2] = (int16_t) (here[x + 2] + err * 7 / 16);
            next[x] = (int16_t) (next[x] + err * 3 / 16);
            next[x + 1] = (int16_t) (next[x + 1] + err * 5 / 16);
            next[x + 2] = (int16_t) (next[x + 2] + err / 16);
            grey |= tone_is_grey(level);
            out[x] = (uint8_t) level;
        }
    }
    return grey;
}
