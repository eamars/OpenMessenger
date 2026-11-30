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

static uint8_t figure_greys[FIGURE_GREY_POSES][FIGURE_SIZE * FIGURE_SIZE];


static int figure_hex(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}


// The grey poses: a line a row, two hex digits a pixel
static esp_err_t figure_grey_init(void) {
    size_t pixel = 0;
    for (const char *at = figure_grey_start; at + 1 < figure_grey_end && *at != '\0'; at += 1) {
        if (*at == '\r' || *at == '\n') {
            continue;
        }
        int high = figure_hex(at[0]);
        int low = figure_hex(at[1]);
        if (high < 0 || low < 0 || pixel >= sizeof(figure_greys)) {
            break;
        }
        ((uint8_t *) figure_greys)[pixel++] = (uint8_t) (high << 4 | low);
        at += 1;
    }
    if (pixel != sizeof(figure_greys)) {
        ESP_LOGE(TAG, "claude_chan_grey.txt: %u pixels read, %u expected", (unsigned) pixel,
                 (unsigned) sizeof(figure_greys));
        return ESP_ERR_INVALID_SIZE;
    }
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


const uint8_t *figure_grey(figure_grey_pose_t pose) {
    return figure_greys[pose < FIGURE_GREY_POSES ? pose : FIGURE_GREY_AHEAD];
}


const uint8_t *figure_pose(figure_pose_t pose) {
    return figure_bits[pose < FIGURE_POSES ? pose : FIGURE_AHEAD];
}
