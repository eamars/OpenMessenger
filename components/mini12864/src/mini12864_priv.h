#ifndef MINI12864_PRIV_H_
#define MINI12864_PRIV_H_

/*
 * The core's parts, shared between its files only.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mini12864.h"

// The panel's memory: 8 pages of 8 rows, a byte a column, the top row the lowest bit
#define MINI12864_PAGES (MINI12864_HEIGHT / 8)
#define MINI12864_PLANE_BYTES (MINI12864_WIDTH * MINI12864_PAGES)

// A level in steps of 1/64, so an 8 x 8 Bayer matrix's thresholds fall between levels: 0 to 448
#define TONE_SUB 64
#define TONE_TOP (TONE_SUB * (MINI12864_LEVELS - 1))

extern const uint8_t mini12864_bayer[8][8];

/**
 * The tone curve, a grey (0 black to 255 the glass) to a share of frames lit, 0 to TONE_TOP.
 *
 * @param negative shown as its negative.
 * @param exact each grey its nearest level, no curve.
 */
void tone_build(uint16_t *lut, uint16_t gamma_x100, bool negative, bool exact);

/**
 * A picture to levels, 0 to MINI12864_LEVELS - 1, a byte a pixel.
 *
 * @return true when a pixel is between black and the glass.
 */
bool tone_bayer(const uint8_t *pixels, const uint16_t *lut, uint8_t *levels);

bool tone_diffuse(const uint8_t *pixels, const uint16_t *lut, uint8_t *levels);

// Each pixel's place in the cycle, and the frames each level is lit in
void planes_init(void);

/**
 * Levels to the panel's frames, each MINI12864_PLANE_BYTES in its page order.
 *
 * @param grey false when every level is 0 or the top: one frame is made.
 */
void planes_build(const uint8_t *levels, uint8_t *planes, bool grey);

// One bit: a pixel lit from 128 up, one frame
void planes_threshold(const uint8_t *pixels, bool negative, uint8_t *plane);

// The UC1701's commands; each returns the bytes written
size_t uc1701_setup(uint8_t *out, bool flipped);
size_t uc1701_display_on(uint8_t *out, uint8_t contrast);
size_t uc1701_way_up(uint8_t *out, bool flipped);
size_t uc1701_contrast(uint8_t *out, uint8_t contrast);
// A page's address at the panel's first column: 3 bytes
void uc1701_page_address(uint8_t *out, int page, bool flipped);

#endif  // MINI12864_PRIV_H_
