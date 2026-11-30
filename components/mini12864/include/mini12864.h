#ifndef MINI12864_H_
#define MINI12864_H_

/*
 * The mini 12864's panel (128 x 64, a UC1701, a one-bit negative STN glass) as a framebuffer of grey.
 *
 * Draw into mini12864_framebuffer(), a byte a pixel, rows from the top: 0 black, 255 the glass at its brightest, as
 * the eye sees it (LVGL's L8). Then mini12864_present(): the picture is turned once into the panel's 8 levels and
 * its 7 frames, and the refresh shows them from its next turn. A picture with only 0 and 255 is one frame: its
 * changed pages are sent once and nothing more. A picture with grey is sent a frame at a time, 60 times a second,
 * each pixel lit in as many of every 7 frames as its level; the glass is slow and shows the average.
 *
 * Calls are from one task (the one that draws), except mini12864_refresh() (the port's) and mini12864_copy() and
 * mini12864_stats() (any task).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mini12864_config.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MINI12864_WIDTH 128
#define MINI12864_HEIGHT 64
#define MINI12864_PIXELS (MINI12864_WIDTH * MINI12864_HEIGHT)

#define MINI12864_BLACK 0
#define MINI12864_GLASS 255

// The refresh's rate while a picture has grey: the probes' best (ADR-003; 160 to 190 beat with the panel's own scan)
#define MINI12864_REFRESH_HZ 60
// A pixel's levels: lit in 0 to 7 frames of every 7
#define MINI12864_LEVELS 8
#define MINI12864_FRAMES 7

// The panel's contrast (its drive voltage) and the tone curve's gamma, in hundredths
#define MINI12864_CONTRAST_MAX 63
#define MINI12864_GAMMA_MIN 100
#define MINI12864_GAMMA_MAX 250

// Measured on one unit (ADR-003): the contrast the owner chose on the calibration page, the gamma that gave the
// darks back
#define MINI12864_DEFAULT_CONTRAST 61
#define MINI12864_DEFAULT_GAMMA 160

typedef struct {
    uint8_t contrast;       // 0 to MINI12864_CONTRAST_MAX
    uint16_t gamma_x100;    // MINI12864_GAMMA_MIN to MINI12864_GAMMA_MAX; 100 a straight line
} mini12864_settings_t;

// How a picture becomes levels: mini12864_present()'s flags
#define MINI12864_MOTION 0x00u      // ordered (Bayer): a pixel's pattern stays while its grey does, so motion does not crawl
#define MINI12864_STILL 0x01u       // error diffusion: finer grain for a still picture, but it crawls as a picture moves
#define MINI12864_EXACT 0x02u       // no tone curve and no dither: each grey its nearest level, the panel's own (the
                                    // calibration's levels)

// The picture last presented, with how it is shown
typedef struct {
    bool negative;          // shown as its negative (mini12864_set_negative())
    bool grey;              // it has levels between black and the glass, so the refresh sends it 60 times a second
} mini12864_shown_t;

typedef struct {
    uint32_t presents;          // pictures presented
    uint32_t present_us;        // the last present's conversion
    uint32_t present_us_max;
    uint32_t present_us_sum;    // all presents', for an average over a run (it wraps)
    uint32_t refreshes;         // refreshes that sent pages
    uint32_t pages;             // pages sent
    uint32_t refresh_us;        // the last sending refresh's own time, its wait for the bus left out
    uint32_t refresh_us_max;
    uint32_t send_us;           // the last sending refresh's wait for the bus
    uint32_t refresh_us_sum;    // all sending refreshes', for averages (they wrap)
    uint32_t send_us_sum;
    bool grey;                  // the picture shown has grey
} mini12864_stats_t;

/**
 * Start the panel: the port's set-up first (its own init, which the app calls with its pins), then this. Clears the
 * panel to the glass and starts the refresh.
 *
 * @param settings contrast and gamma, NULL for the defaults.
 * @param flipped the picture turned 180 degrees, as a panel mounted upside down needs.
 * @return false when memory or the port failed.
 */
bool mini12864_init(const mini12864_settings_t *settings, bool flipped);

/**
 * The buffer to draw into: MINI12864_PIXELS bytes, rows from the top. It keeps what was drawn after a present.
 */
uint8_t *mini12864_framebuffer(void);

/**
 * Hand the picture drawn to the refresh, which shows it from its next turn. A picture equal to the last, shown the
 * same way, costs a compare. Waits while the last present has not been taken by a refresh yet, at most a refresh's
 * period: an animation is paced by it, and no frame is half one picture and half the next.
 *
 * @param flags MINI12864_MOTION or MINI12864_STILL, with MINI12864_EXACT.
 */
void mini12864_present(unsigned flags);

/**
 * Show pictures from the next present as their negative: what is drawn black shows as the glass, and the glass as
 * black (the pager's idle clock). Part of the picture, so it changes with the picture it is presented with.
 */
void mini12864_set_negative(bool negative);

/**
 * Turn the picture 180 degrees, or back; the refresh sends every page again.
 */
void mini12864_set_flipped(bool flipped);

bool mini12864_flipped(void);

/**
 * Contrast and gamma. The contrast is sent at the next refresh; the gamma applies from the next present.
 */
void mini12864_set_settings(const mini12864_settings_t *settings);

void mini12864_get_settings(mini12864_settings_t *settings);

/**
 * The picture as last presented, for a snap: what was drawn, before the tone curve and the negative.
 *
 * @param out MINI12864_PIXELS bytes.
 * @param shown how it is shown, or NULL.
 */
void mini12864_copy(uint8_t *out, mini12864_shown_t *shown);

void mini12864_stats(mini12864_stats_t *stats);

/**
 * The refresh's turn: the port calls it MINI12864_REFRESH_HZ times a second from a task of its own. It takes a new
 * picture, sends the panel's commands, and sends the frame due, only the pages that changed.
 */
void mini12864_refresh(void);

#ifdef __cplusplus
}
#endif

#endif  // MINI12864_H_
