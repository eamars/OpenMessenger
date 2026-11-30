#ifndef FIGURE_H_
#define FIGURE_H_

#include <stdint.h>

#include "esp_err.h"

// Claude-chan: fonts/claude_chan.txt (one bit, four poses: the test screen's), and fonts/claude_chan_grey.txt (the
// hello's), embedded as they are and read once at the start
#define FIGURE_SIZE 48
#define FIGURE_ROW_BYTES (FIGURE_SIZE / 8)

typedef enum {
    FIGURE_AHEAD = 0,
    FIGURE_LEFT,
    FIGURE_RIGHT,
    FIGURE_BLINK,
    FIGURE_POSES,
} figure_pose_t;

/**
 * Read the poses from the embedded text: FIGURE_POSES of FIGURE_SIZE rows, '#' a lit pixel.
 *
 * @return ESP_OK, or ESP_ERR_INVALID_SIZE when the text is not that shape.
 */
esp_err_t figure_init(void);

/**
 * A pose as one-bit rows for frame_bits(): FIGURE_SIZE rows of FIGURE_ROW_BYTES.
 */
const uint8_t *figure_pose(figure_pose_t pose);

// The hello's figure in grey (ADR-003): the owner's picture, 48 x 48, ahead and blinking
typedef enum {
    FIGURE_GREY_AHEAD = 0,
    FIGURE_GREY_BLINK,
    FIGURE_GREY_POSES,
} figure_grey_pose_t;

/**
 * A grey pose: FIGURE_SIZE rows of FIGURE_SIZE bytes, 0 black to 255 the glass.
 */
const uint8_t *figure_grey(figure_grey_pose_t pose);

#endif  // FIGURE_H_
