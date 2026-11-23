#ifndef FONT_H_
#define FONT_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

// A glyph as the BDF gives it (scripts/bdf2font.py): its advance, its box and the box's offset from the pen, and its
// bits, w * h row by row, MSB first
typedef struct {
    uint8_t dx;
    uint8_t w;
    uint8_t h;
    int8_t xoff;
    int8_t yoff;
    const uint8_t *bits;
} font_glyph_t;

// A font blob embedded in the image, and what the screens' grid takes from it (as tools/ui_mock/pager_12864.py's
// Faces): the line's height and the baseline in a line
typedef struct {
    const uint8_t *index;
    const uint8_t *bitmaps;
    uint32_t count;
    font_glyph_t zero;          // the "0", whose box a missing character is drawn as
} font_t;

// The two faces: Fusion Pixel 12 px for what messages say, 10 px for the band and small words
extern font_t font_body;
extern font_t font_small;

/**
 * Read both embedded blobs.
 *
 * @return ESP_OK, or ESP_ERR_INVALID_STATE when a blob is not one bdf2font.py made.
 */
esp_err_t font_init(void);

/**
 * A character's glyph.
 *
 * @return false when the font has none; *glyph is then the "0"'s box, drawn as an outline (panel.py's box).
 */
bool font_glyph(const font_t *font, uint32_t code, font_glyph_t *glyph);

#endif  // FONT_H_
