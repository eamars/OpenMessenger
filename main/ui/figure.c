#include <string.h>

#include "esp_log.h"

#include "figure.h"

#define TAG "Figure"

// fonts/claude_chan.txt, by EMBED_TXTFILES (main/CMakeLists.txt): the drawing is kept in one place, the text file the
// mock-ups read too
extern const char figure_text_start[] asm("_binary_claude_chan_txt_start");
extern const char figure_text_end[] asm("_binary_claude_chan_txt_end");

static uint8_t figure_bits[FIGURE_POSES][FIGURE_SIZE * FIGURE_ROW_BYTES];

// fonts/claude_chan_grey.txt (tools/grey_probe/figure_grey.py): the hello's, from the owner's picture (ADR-003)
extern const char figure_grey_start[] asm("_binary_claude_chan_grey_txt_start");
extern const char figure_grey_end[] asm("_binary_claude_chan_grey_txt_end");

static uint8_t figure_greys[FIGURE_GREY_POSES_MAX][FIGURE_GREY_MAX * FIGURE_GREY_MAX];
static int figure_grey_side;
static int figure_grey_count;


static int figure_hex(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}


// The grey poses: a line a row, two hex digits a pixel; the side from the first line, the poses from the lines
static esp_err_t figure_grey_init(void) {
    const char *first_end = memchr(figure_grey_start, '\n', (size_t) (figure_grey_end - figure_grey_start));
    int side = first_end != NULL ? (int) (first_end - figure_grey_start) / 2 : 0;
    if (side < 1 || side > FIGURE_GREY_MAX) {
        ESP_LOGE(TAG, "claude_chan_grey.txt: a side of %d, 1 to %d expected", side, FIGURE_GREY_MAX);
        return ESP_ERR_INVALID_SIZE;
    }
    int rows = 0;
    int col = 0;
    for (const char *at = figure_grey_start; at < figure_grey_end && *at != '\0'; at += 1) {
        if (*at == '\r') {
            continue;
        }
        if (*at == '\n') {
            if (col != 0 && col != side) {
                break;
            }
            rows += col == side ? 1 : 0;
            col = 0;
            continue;
        }
        int high = figure_hex(at[0]);
        int low = at + 1 < figure_grey_end ? figure_hex(at[1]) : -1;
        if (high < 0 || low < 0 || col >= side || rows >= FIGURE_GREY_POSES_MAX * side) {
            break;
        }
        figure_greys[rows / side][(rows % side) * side + col] = (uint8_t) (high << 4 | low);
        col += 1;
        at += 1;
    }
    if (rows == 0 || rows % side != 0 || col != 0) {
        ESP_LOGE(TAG, "claude_chan_grey.txt: %d whole rows of %d, a multiple expected", rows, side);
        return ESP_ERR_INVALID_SIZE;
    }
    figure_grey_side = side;
    figure_grey_count = rows / side;
    return ESP_OK;
}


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
    return figure_grey_init();
}


int figure_grey_size(void) {
    return figure_grey_side;
}


int figure_grey_poses(void) {
    return figure_grey_count;
}


const uint8_t *figure_grey(int pose) {
    return figure_greys[pose >= 0 && pose < figure_grey_count ? pose : 0];
}


const uint8_t *figure_pose(figure_pose_t pose) {
    return figure_bits[pose < FIGURE_POSES ? pose : FIGURE_AHEAD];
}
