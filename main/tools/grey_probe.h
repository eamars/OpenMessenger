#ifndef GREY_PROBE_H_
#define GREY_PROBE_H_

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t frames;
    uint32_t hz_x10;    // the rate reached, in tenths of a hertz
    uint32_t send_us;   // a frame's send, on average
} grey_probe_result_t;

// Rows of a picture a console line carries
#define GREY_ROWS_A_LINE 8
// Frames in a cycle at most: a level is a hex digit
#define GREY_STEPS_MAX 15

/**
 * Grey by frame-rate control, for `seconds`, the frame written `hz` times a second at most; then the frame drawn
 * before. Blocks; called by the UI task only.
 *
 * @param mode 0: a bar for each level (0 to steps), every pixel in step; 1: the bars, each pixel at its own phase;
 *             2: the picture set by grey_probe_set_rows(), each pixel at its own phase.
 * @param steps frames in a cycle, 2 to GREY_STEPS_MAX: the picture's levels above it are shown as it.
 */
void grey_probe_run(uint32_t seconds, uint32_t hz, int mode, uint32_t steps);

/**
 * GREY_ROWS_A_LINE rows of the picture from row `first`: a hex digit a pixel, 0 (blank) to the steps a run will use
 * (lit every frame).
 *
 * @return false when the row or the digits are not that.
 */
bool grey_probe_set_rows(int first, const char *hex);

void grey_probe_last(grey_probe_result_t *result);

#endif  // GREY_PROBE_H_
