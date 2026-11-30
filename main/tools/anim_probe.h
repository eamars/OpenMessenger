#ifndef ANIM_PROBE_H_
#define ANIM_PROBE_H_

#include <stdbool.h>
#include <stdint.h>

#include "knob.h"

// What the animation probe shows
typedef enum {
    ANIM_BANNER = 0,    // text scrolling by fractions of a pixel, its grey from the motion
    ANIM_BANNER_STEP,   // the same text in whole-pixel steps, one bit, to compare
    ANIM_GIF,           // the frames sent with `animgif`, looped
    ANIM_RAY,           // a ray caster drawn live; the knob turns, a click stops or walks, Back ends it
    ANIM_CONTRAST,      // a game's calibration screen: the knob sets the contrast live, a click keeps it, Back undoes
} anim_demo_t;

// How a frame's grey becomes the panel's 8 levels
typedef enum {
    ANIM_BAYER = 0,     // ordered: a pixel keeps its pattern while its grey stays, so motion does not boil
    ANIM_DIFFUSE,       // Floyd-Steinberg error diffusion, best for a still picture
} anim_dither_t;

typedef struct {
    uint32_t frames;        // frames sent to the panel
    uint32_t hz_x10;        // their rate, in tenths of a hertz
    uint32_t render_us;     // a frame's drawing and dithering, on average
    uint32_t send_us;       // a frame's send, on average
    uint8_t contrast;       // the panel's contrast when the run ended
} anim_probe_result_t;

// A knob event the demo may take, or false when none waits (the UI's queue, peeked)
typedef bool (*anim_take_knob_t)(knob_event_t *event);

/**
 * Show a demo for `seconds` (Back ends it sooner), the panel written 60 times a second, each pixel's level spread over
 * 7 frames by a running remainder; then the frame the UI drew before. Blocks; called by the UI task only.
 *
 * @param rate the banner's speed in pixels a second, or the GIF's frames a second; 0 for the default.
 * @param gamma_x100 the tone curve before the dither, in hundredths: ink = 255 * (ink / 255) ^ gamma; above 100
 *                   lightens the darks and mid-tones. 0 for 100, none.
 */
void anim_probe_run(uint32_t seconds, anim_demo_t demo, anim_dither_t dither, uint32_t rate, uint32_t gamma_x100,
                    anim_take_knob_t take);

void anim_probe_last(anim_probe_result_t *result);

/**
 * The banner's text, UTF-8, kept until the next. NULL for the default.
 */
bool anim_probe_set_text(const char *utf8);

/**
 * A part of a GIF frame: `part` (0 to 3) is 16 rows, given as base64 of their 2,048 grey bytes (0 dark, 255 bright).
 * Frames are taken in order; frame 0 part 0 starts a new clip.
 *
 * @return false when the frame is out of order or past the most kept, or the data is not that.
 */
bool anim_probe_set_gif(int frame, int part, const char *base64);

// The frames of the clip kept
int anim_probe_gif_frames(void);

#endif  // ANIM_PROBE_H_
