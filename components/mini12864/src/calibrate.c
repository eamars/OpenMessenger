/*
    The calibration page, as the owner used it in the probes (ADR-003): a game's calibration screen. Its first step
    shows the panel's own levels (MINI12864_EXACT), so the contrast is set on the glass's response alone; the second
    shows greys evenly spaced through the tone curve, so the gamma is set by the eye.
*/
#include <stdio.h>

#include "mini12864.h"
#include "mini12864_calibrate.h"
#include "mini12864_draw.h"

#define CALIBRATE_CELLS 16
#define CALIBRATE_CELL_W 5
#define CALIBRATE_CELL_GAP 2
#define CALIBRATE_CONTRAST_A_CELL 4
#define CALIBRATE_GAMMA_STEP 10

static const mini12864_text_t *calibrate_text;
static mini12864_settings_t calibrate_before;
static mini12864_step_t calibrate_at;


// A level's grey: its nearest level is exactly it (MINI12864_EXACT)
static uint8_t calibrate_level(int level) {
    return (uint8_t) ((level * 255 + (MINI12864_LEVELS - 1) / 2) / (MINI12864_LEVELS - 1));
}


void mini12864_calibrate_begin(const mini12864_text_t *text) {
    calibrate_text = text;
    mini12864_get_settings(&calibrate_before);
    calibrate_at = MINI12864_STEP_CONTRAST;
}


mini12864_step_t mini12864_calibrate_step(void) {
    return calibrate_at;
}


mini12864_calibrate_result_t mini12864_calibrate_key(mini12864_key_t key) {
    if (key == MINI12864_KEY_BACK) {
        mini12864_set_settings(&calibrate_before);
        return MINI12864_CALIBRATE_UNDONE;
    }
    if (key == MINI12864_KEY_CLICK) {
        if (calibrate_at == MINI12864_STEP_CONTRAST) {
            calibrate_at = MINI12864_STEP_GAMMA;
            return MINI12864_CALIBRATE_OPEN;
        }
        return MINI12864_CALIBRATE_KEPT;
    }
    mini12864_settings_t settings;
    mini12864_get_settings(&settings);
    int more = key == MINI12864_KEY_CW ? 1 : -1;
    if (calibrate_at == MINI12864_STEP_CONTRAST) {
        int contrast = settings.contrast + more;
        settings.contrast = (uint8_t) (contrast < 0 ? 0 : (contrast > MINI12864_CONTRAST_MAX ? MINI12864_CONTRAST_MAX
                                                                                              : contrast));
    }
    else {
        int gamma = settings.gamma_x100 + more * CALIBRATE_GAMMA_STEP;
        settings.gamma_x100 = (uint16_t) (gamma < MINI12864_GAMMA_MIN ? MINI12864_GAMMA_MIN
                                                                       : (gamma > MINI12864_GAMMA_MAX ? MINI12864_GAMMA_MAX
                                                                                                      : gamma));
    }
    mini12864_set_settings(&settings);
    return MINI12864_CALIBRATE_OPEN;
}


// The slider: CALIBRATE_CELLS cells, those up to the value filled; the value at the right
static void calibrate_slider(int filled, const char *value) {
    int x = 1;
    for (int idx = 0; idx < CALIBRATE_CELLS; idx += 1) {
        if (idx < filled) {
            mini12864_draw_rect(x, 47, CALIBRATE_CELL_W, 7, MINI12864_BLACK);
        }
        else {
            mini12864_draw_outline(x, 47, CALIBRATE_CELL_W, 7, MINI12864_BLACK);
        }
        x += CALIBRATE_CELL_W + CALIBRATE_CELL_GAP;
    }
    int width = calibrate_text->width(value, true);
    calibrate_text->draw(MINI12864_WIDTH - width, 54, value, MINI12864_BLACK, true);
}


unsigned mini12864_calibrate_draw(void) {
    mini12864_settings_t settings;
    mini12864_get_settings(&settings);
    const uint8_t black = calibrate_level(0);
    const uint8_t glass = calibrate_level(MINI12864_LEVELS - 1);
    char value[8];
    mini12864_draw_fill(glass);
    if (calibrate_at == MINI12864_STEP_CONTRAST) {
        calibrate_text->draw(2, 8, "Both circles just visible", black, false);
        // A circle a level off black, and one a level off the glass
        mini12864_draw_rect(2, 11, 60, 24, black);
        mini12864_draw_circle(32, 23, 8, calibrate_level(1));
        mini12864_draw_outline(66, 11, 60, 24, black);
        mini12864_draw_circle(96, 23, 8, calibrate_level(MINI12864_LEVELS - 2));
        for (int level = 0; level < MINI12864_LEVELS; level += 1) {
            mini12864_draw_rect(level * 16, 37, 16, 8, calibrate_level(MINI12864_LEVELS - 1 - level));
        }
        int filled = (settings.contrast + CALIBRATE_CONTRAST_A_CELL - 1) / CALIBRATE_CONTRAST_A_CELL;
        snprintf(value, sizeof(value), "%u", (unsigned) settings.contrast);
        calibrate_slider(filled, value);
        calibrate_text->draw(2, 63, "Click: next   Back: undo", black, false);
        return MINI12864_STILL | MINI12864_EXACT;
    }
    calibrate_text->draw(2, 8, "Make the steps even", black, false);
    // Greys evenly spaced, as a picture's would be, through the tone curve
    for (int level = 0; level < MINI12864_LEVELS; level += 1) {
        mini12864_draw_rect(level * 16, 11, 16, 34, calibrate_level(MINI12864_LEVELS - 1 - level));
    }
    int filled = (settings.gamma_x100 - MINI12864_GAMMA_MIN) / CALIBRATE_GAMMA_STEP + 1;
    snprintf(value, sizeof(value), "%u.%u", (unsigned) (settings.gamma_x100 / 100),
             (unsigned) (settings.gamma_x100 % 100 / 10));
    calibrate_slider(filled, value);
    calibrate_text->draw(2, 63, "Click: keep   Back: undo", black, false);
    return MINI12864_STILL;
}
