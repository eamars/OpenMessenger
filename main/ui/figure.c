#include <string.h>

#include "esp_log.h"

#include "figure.h"

#define TAG "Figure"

// fonts/claude_chan.txt, by EMBED_TXTFILES (main/CMakeLists.txt): the drawing is kept in one place, the text file the
// mock-ups read too
extern const char figure_text_start[] asm("_binary_claude_chan_txt_start");
extern const char figure_text_end[] asm("_binary_claude_chan_txt_end");

static uint8_t figure_bits[FIGURE_POSES][FIGURE_SIZE * FIGURE_ROW_BYTES];


esp_err_t figure_init(void) {
    memset(figure_bits, 0, sizeof(figure_bits));
    const char *at = figure_text_start;
    int row = 0;
    int col = 0;
    for (; at < figure_text_end && *at != '\0'; at += 1) {
        char c = *at;
        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            if (col != 0) {
                if (col != FIGURE_SIZE) {
                    break;
                }
                row += 1;
                col = 0;
            }
            continue;
        }
        if (row >= FIGURE_POSES * FIGURE_SIZE || col >= FIGURE_SIZE) {
            break;
        }
        if (c == '#') {
            int pose = row / FIGURE_SIZE;
            int y = row % FIGURE_SIZE;
            figure_bits[pose][y * FIGURE_ROW_BYTES + col / 8] |= (uint8_t) (0x80u >> (col % 8));
        }
        col += 1;
    }
    if (col == FIGURE_SIZE) {
        row += 1;
    }
    if (row != FIGURE_POSES * FIGURE_SIZE) {
        ESP_LOGE(TAG, "claude_chan.txt: %d rows of %d read, %d expected", row, FIGURE_SIZE, FIGURE_POSES * FIGURE_SIZE);
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}


const uint8_t *figure_pose(figure_pose_t pose) {
    return figure_bits[pose < FIGURE_POSES ? pose : FIGURE_AHEAD];
}
