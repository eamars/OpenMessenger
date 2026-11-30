#ifndef DISPLAY_H_
#define DISPLAY_H_

#include <stdbool.h>

#include "esp_err.h"

#include "mini12864.h"

// The mini 12864's panel, driven by components/mini12864 (ADR-003): 128 x 64 pixels of grey
#define DISPLAY_WIDTH MINI12864_WIDTH
#define DISPLAY_HEIGHT MINI12864_HEIGHT
// A one-bit picture's row, its leftmost pixel the top bit (the snaps' mono_rows, the hello's bubble)
#define DISPLAY_ROW_BYTES (DISPLAY_WIDTH / 8)
#define DISPLAY_FRAME_BYTES (DISPLAY_ROW_BYTES * DISPLAY_HEIGHT)

/**
 * The panel on this board's pins: the driver's port, then the driver, the panel cleared to the glass and its
 * refresh started.
 *
 * @param settings contrast and gamma, as stored.
 * @param flipped the picture turned 180 degrees, as a panel mounted upside down needs.
 * @param task_priority the refresh task's: above whatever draws, so a frame of grey is never late.
 */
esp_err_t display_init(const mini12864_settings_t *settings, bool flipped, int task_priority);

#endif  // DISPLAY_H_
