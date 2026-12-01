#ifndef DOOM_VIDEO_H_
#define DOOM_VIDEO_H_

#include <stdint.h>

// The picture's timings (i_video.c), for the console's stats
typedef struct {
    uint32_t frames;        // frames presented
    uint32_t fps_x10;       // over the last whole second, times 10
    uint32_t render_us;     // the last frame's drawing by the engine: from one present's end to the next frame's start
    uint32_t convert_us;    // the last 256 x 128 to 128 x 64 grey
    uint32_t present_us;    // the last present to the driver, its wait for the refresh included
} doom_video_stats_t;

void doom_video_stats(doom_video_stats_t *stats);

#endif  // DOOM_VIDEO_H_
