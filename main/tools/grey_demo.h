#ifndef GREY_DEMO_H_
#define GREY_DEMO_H_

#include <stdbool.h>
#include <stdint.h>

#include "knob.h"

/*
 * The driver's demos (ADR-003): the probes that showed the panel can show grey, rebuilt on components/mini12864, so
 * what the owner saw can be seen again and timed.
 */

typedef enum {
    DEMO_LEVELS = 0,    // the 8 levels as bars, the panel's own (no tone curve), presented once
    DEMO_PICTURE,       // the clip's first frame (a photo sent as a clip of one), presented once
    DEMO_CLIP,          // the clip's frames, looped at a rate
    DEMO_RAY,           // a ray caster drawn live; the knob turns, a click stops or walks
    DEMO_FIELDS,        // a probe of colour by fields: the backlight red and blue in turn, each half of the panel
                        // lit in one colour's fields only (`rate` fields a second, 0 for 16)
    DEMO_COLOUR,        // the colour calibration page: the fields' rate, a dark gap, the colours and the backlight's
                        // order set with the knob live; Back ends it
    DEMOS,
} grey_demo_t;

typedef struct {
    uint32_t frames;            // pictures drawn and presented
    uint32_t hz_x10;            // their rate, in tenths of a hertz
    uint32_t draw_us;           // a picture's drawing, on average
    uint32_t present_us;        // a picture's present (its tone, dither and frames, and any wait), on average
    uint32_t convert_us;        // the driver's own conversion of a picture, on average
    uint32_t refresh_hz_x10;    // refreshes that sent pages, a second, in tenths
    uint32_t refresh_us;        // a sending refresh's own time, on average, its wait for the bus left out
    uint32_t send_us;           // a sending refresh's wait for the bus, on average
} grey_demo_result_t;

// A knob event the demo may take, or false when none waits (the UI's queue, peeked)
typedef bool (*grey_demo_take_knob_t)(knob_event_t *event);

/**
 * Show a demo for `seconds` (Back ends it sooner); the UI draws its screen again afterwards. Blocks; called by the UI
 * task only.
 *
 * @param still error diffusion; false, ordered (Bayer).
 * @param rate the clip's frames a second, 0 for 16.
 */
void grey_demo_run(uint32_t seconds, grey_demo_t demo, bool still, uint32_t rate, grey_demo_take_knob_t take);

void grey_demo_last(grey_demo_result_t *result);

const char *grey_demo_name(grey_demo_t demo);

/**
 * A part of a clip's frame: `part` (0 to 3) is 16 rows, given as base64 of their 2,048 grey bytes (0 dark, 255
 * bright). Frames are taken in order; frame 0 part 0 starts a new clip.
 *
 * @return false when the frame is out of order or past the most kept, or the data is not that.
 */
bool grey_demo_set_clip(int frame, int part, const char *base64);

// The frames of the clip kept
int grey_demo_clip_frames(void);

#endif  // GREY_DEMO_H_
