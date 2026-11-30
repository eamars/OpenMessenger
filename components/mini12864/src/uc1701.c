/*
    The UC1701's commands, as the OpenTrickler firmware sends them (its src/display.c, the set-up u8g2's driver sent,
    byte for byte). The panel is never inverted by its own command: a 1 is a lit pixel, and the driver works the
    picture out as the eye sees it, the negative included.
*/
#include <string.h>

#include "mini12864_priv.h"

// The controller has 132 columns; turned 180 degrees, the panel's 128 start at the fifth
#define UC1701_FLIPPED_COLUMN 4

static const uint8_t uc1701_setup_bytes[] = {
    0xe2,           // reset
    0xae,           // display off
    0x40,           // start line 0
    0xa6,           // a 1 is a lit pixel: never inverted
    0xa2,           // bias 1/9
    0x2f,           // power: booster, regulator and follower on
    0xf8, 0x00,     // booster 4x
    0x23,           // V0 resistor ratio
    0xac,           // indicator
};


size_t uc1701_setup(uint8_t *out, bool flipped) {
    memcpy(out, uc1701_setup_bytes, sizeof(uc1701_setup_bytes));
    return sizeof(uc1701_setup_bytes) + uc1701_way_up(out + sizeof(uc1701_setup_bytes), flipped);
}


size_t uc1701_display_on(uint8_t *out, uint8_t contrast) {
    out[0] = 0xa4;      // pixels from memory
    out[1] = 0xaf;      // display on
    return 2 + uc1701_contrast(out + 2, contrast);
}


size_t uc1701_way_up(uint8_t *out, bool flipped) {
    out[0] = flipped ? 0xa1 : 0xa0;     // columns
    out[1] = flipped ? 0xc0 : 0xc8;     // rows
    return 2;
}


size_t uc1701_contrast(uint8_t *out, uint8_t contrast) {
    out[0] = 0x81;
    out[1] = (uint8_t) (contrast & 0x3f);
    return 2;
}


void uc1701_page_address(uint8_t *out, int page, bool flipped) {
    uint8_t column = flipped ? UC1701_FLIPPED_COLUMN : 0;
    out[0] = (uint8_t) (0x10 | (column >> 4));
    out[1] = (uint8_t) (column & 0x0f);
    out[2] = (uint8_t) (0xb0 | page);
}
