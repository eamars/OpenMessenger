#ifndef DOOM_VIDEO_H_
#define DOOM_VIDEO_H_

#include <stdbool.h>
#include <stdint.h>

// The picture's timings (i_video.c), for the console's stats
typedef struct {
    uint32_t frames;        // frames presented
    uint32_t fps_x10;       // over the last whole second, times 10
    uint32_t engine_us;     // the engine between two frames: its tics, its drawing, and its wait for the next tic
    uint32_t convert_us;    // the last 256 x 128 to 128 x 64 grey
    uint32_t present_us;    // the last present to the driver, its wait for the refresh included
    int palette;            // Doom's palette now: 0 normal, 1 to 8 damage, 9 to 12 a pick-up, 13 the radiation suit
    uint32_t backlight;     // the backlight's colour now, 0xRRGGBB (ADR-006)
} doom_video_stats_t;

void doom_video_stats(doom_video_stats_t *stats);

/**
 * The lock a frame is presented under with its HUD's values (i_video.c). Made before the console starts.
 */
bool doom_video_init(void);

/**
 * Held by a snap while it reads the picture presented and its HUD's values, so both are one frame's.
 */
void doom_video_lock(void);

void doom_video_unlock(void);

#endif  // DOOM_VIDEO_H_
