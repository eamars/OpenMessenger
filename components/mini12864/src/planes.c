/*
    Levels to the panel's 7 frames, laid out in its own page order, so a refresh only sends.

    A pixel at level k is lit in frame f when (f * k + phase) % 7 < k: in exactly k of every 7, spread evenly (7 is
    prime, so every k steps through all 7 places). Each pixel's phase comes from a Bayer matrix moved off the dither's,
    so neighbours differ and a grey area shimmers finely instead of pulsing as one (the probes, ADR-003).
*/
#include <string.h>

#include "mini12864_priv.h"

// A pixel's place in the cycle, by its row and column in an 8 x 8 tile
static uint8_t planes_phase[8][8];
// The frames a level is lit in at a phase, spread a frame a byte: frames 0 to 3 in the low word's bytes, 4 to 6 in
// the high word's, each byte 0 or 1. A column's 8 pixels, each shifted to its row's bit and or-ed, give the column's
// byte in every frame at once
static uint32_t planes_spread[MINI12864_LEVELS][MINI12864_FRAMES][2];


void planes_init(void) {
    for (int y = 0; y < 8; y += 1) {
        for (int x = 0; x < 8; x += 1) {
            planes_phase[y][x] = (uint8_t) (mini12864_bayer[(y + 3) & 7][(x + 5) & 7] * MINI12864_FRAMES / 64);
        }
    }
    for (int k = 0; k < MINI12864_LEVELS; k += 1) {
        for (int p = 0; p < MINI12864_FRAMES; p += 1) {
            uint32_t spread[2] = {0, 0};
            for (int f = 0; f < MINI12864_FRAMES; f += 1) {
                if ((f * k + p) % MINI12864_FRAMES < k) {
                    spread[f / 4] |= 1u << ((f % 4) * 8);
                }
            }
            planes_spread[k][p][0] = spread[0];
            planes_spread[k][p][1] = spread[1];
        }
    }
}


void planes_build(const uint8_t *levels, uint8_t *planes, bool grey) {
    for (int page = 0; page < MINI12864_PAGES; page += 1) {
        const uint8_t *rows = levels + page * 8 * MINI12864_WIDTH;
        uint8_t *out = planes + page * MINI12864_WIDTH;
        if (!grey) {
            for (int x = 0; x < MINI12864_WIDTH; x += 1) {
                const uint8_t *column = rows + x;
                uint8_t byte = 0;
                for (int r = 0; r < 8; r += 1) {
                    byte |= (uint8_t) ((column[r * MINI12864_WIDTH] == MINI12864_LEVELS - 1) << r);
                }
                out[x] = byte;
            }
            continue;
        }
        for (int x = 0; x < MINI12864_WIDTH; x += 1) {
            const uint8_t *column = rows + x;
            uint32_t low = 0;
            uint32_t high = 0;
            for (int r = 0; r < 8; r += 1) {
                const uint32_t *spread = planes_spread[column[r * MINI12864_WIDTH]][planes_phase[r][x & 7]];
                low |= spread[0] << r;
                high |= spread[1] << r;
            }
            out[0 * MINI12864_PLANE_BYTES + x] = (uint8_t) low;
            out[1 * MINI12864_PLANE_BYTES + x] = (uint8_t) (low >> 8);
            out[2 * MINI12864_PLANE_BYTES + x] = (uint8_t) (low >> 16);
            out[3 * MINI12864_PLANE_BYTES + x] = (uint8_t) (low >> 24);
            out[4 * MINI12864_PLANE_BYTES + x] = (uint8_t) high;
            out[5 * MINI12864_PLANE_BYTES + x] = (uint8_t) (high >> 8);
            out[6 * MINI12864_PLANE_BYTES + x] = (uint8_t) (high >> 16);
        }
    }
}


void planes_threshold(const uint8_t *pixels, bool negative, uint8_t *plane) {
    memset(plane, 0, MINI12864_PLANE_BYTES);
    for (int y = 0; y < MINI12864_HEIGHT; y += 1) {
        const uint8_t *in = pixels + y * MINI12864_WIDTH;
        uint8_t *out = plane + (y / 8) * MINI12864_WIDTH;
        uint8_t bit = (uint8_t) (1u << (y & 7));
        for (int x = 0; x < MINI12864_WIDTH; x += 1) {
            if ((in[x] >= 128) != negative) {
                out[x] |= bit;
            }
        }
    }
}
