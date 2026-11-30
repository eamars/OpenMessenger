#ifndef MINI12864_CALIBRATE_H_
#define MINI12864_CALIBRATE_H_

/*
 * The calibration page: two steps, set with the knob live.
 *   1. Contrast: two circles one level off their ground, black and the glass, the 8 levels under them; turned until
 *      both circles are just visible. Its levels are the panel's own (no tone curve), so it measures the glass.
 *   2. Gamma: 8 greys evenly spaced, through the tone curve; turned until the steps look even.
 * A slider in 16 cells under each, the value at its right. A click goes to the next step and, on the last, keeps the
 * values; Back undoes both. The app stores what was kept (mini12864_get_settings()) where it keeps settings.
 *
 * The page's words are drawn by the app, in its own font, through mini12864_text_t: the driver has no font.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MINI12864_KEY_CW = 0,       // a turn clockwise: more
    MINI12864_KEY_CCW,
    MINI12864_KEY_CLICK,
    MINI12864_KEY_BACK,
} mini12864_key_t;

typedef enum {
    MINI12864_CALIBRATE_OPEN = 0,   // still on the page
    MINI12864_CALIBRATE_KEPT,       // the values kept: the app stores them
    MINI12864_CALIBRATE_UNDONE,     // the values as before the page
} mini12864_calibrate_result_t;

typedef enum {
    MINI12864_STEP_CONTRAST = 0,
    MINI12864_STEP_GAMMA,
} mini12864_step_t;

// The app's text: drawn with its baseline at `base`, in `grey`, onto the framebuffer
typedef struct {
    // Draws the text and returns its width in pixels
    int (*draw)(int x, int base, const char *utf8, uint8_t grey, bool bold);
    // The width it would draw
    int (*width)(const char *utf8, bool bold);
} mini12864_text_t;

/**
 * Open the page at its first step; the values now are the ones Back goes back to.
 *
 * @param text the app's text, kept.
 */
void mini12864_calibrate_begin(const mini12864_text_t *text);

/**
 * A key: a turn sets the step's value live, a click goes on or keeps, Back undoes. Draw the page again after it.
 */
mini12864_calibrate_result_t mini12864_calibrate_key(mini12864_key_t key);

mini12864_step_t mini12864_calibrate_step(void);

/**
 * Draw the page onto the framebuffer; the app presents it, with the flags returned (its first step shows the panel's
 * own levels, so it is presented with MINI12864_EXACT).
 *
 * @return mini12864_present()'s flags for it.
 */
unsigned mini12864_calibrate_draw(void);

#ifdef __cplusplus
}
#endif

#endif  // MINI12864_CALIBRATE_H_
