/*
    PrBoom's video for Doom's firmware (ADR-004): the engine draws 256 x 128 palette indices into a frame in internal
    RAM; each 2 x 2 block becomes one pixel of the mini 12864's 128 x 64 grey, its four colours through the palette's
    brightness and averaged, and is presented as a moving picture (Bayer). Doom's colours become greys here, at the
    end: the damage's red and a pick-up's gold come through as flashes of brightness. The mode set-up follows
    esp32-doom's prboom-esp32-compat/i_video.c (PrBoom's, GPLv2 or later).
*/
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"

#include "mini12864.h"

#include "doom_hud.h"
#include "doom_video.h"

#include "doom_engine.h"
#include "doomdef.h"
#include "doomstat.h"
#include "doomtype.h"
#include "i_video.h"
#include "lprintf.h"
#include "r_draw.h"
#include "st_stuff.h"
#include "v_video.h"
#include "w_wad.h"

#include "GAMMATBL.h"

// The palette's colours to brightness, ITU-R BT.601's weights in thousandths
#define DOOM_LUMA_R 299
#define DOOM_LUMA_G 587
#define DOOM_LUMA_B 114

int use_fullscreen = 0;
int use_doublebuffer = 0;

static uint8_t *doom_frame;                 // the engine's screen 0: SCREENWIDTH x SCREENHEIGHT palette indices
static DRAM_ATTR uint8_t doom_grey[256];    // the current palette's colours as greys, 0 black to 255 the glass
static doom_video_stats_t doom_video;
static int64_t doom_presented_at;           // when the last present ended: the engine's drawing starts there
static int64_t doom_second_at;
static uint32_t doom_second_frames;
// Held while a frame is presented with its HUD's values, and while a snap reads both: the two are one frame's
static SemaphoreHandle_t doom_frame_lock;


void doom_video_stats(doom_video_stats_t *stats) {
    *stats = doom_video;
}


bool doom_video_init(void) {
    doom_frame_lock = xSemaphoreCreateMutex();
    return doom_frame_lock != NULL;
}


void doom_video_lock(void) {
    xSemaphoreTake(doom_frame_lock, portMAX_DELAY);
}


void doom_video_unlock(void) {
    xSemaphoreGive(doom_frame_lock);
}


void I_PreInitGraphics(void) {
    doom_frame = heap_caps_malloc(SCREENWIDTH * SCREENHEIGHT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (doom_frame == NULL) {
        I_Error("I_PreInitGraphics: no internal RAM for the %dx%d frame", SCREENWIDTH, SCREENHEIGHT);
    }
}


void I_SetRes(void) {
    for (int i = 0; i < 3; i++) {
        screens[i].width = SCREENWIDTH;
        screens[i].height = SCREENHEIGHT;
        screens[i].byte_pitch = SCREENPITCH;
        screens[i].short_pitch = SCREENPITCH / V_GetModePixelDepth(VID_MODE16);
        screens[i].int_pitch = SCREENPITCH / V_GetModePixelDepth(VID_MODE32);
    }
    // The status bar's background
    screens[4].width = SCREENWIDTH;
    screens[4].height = ST_SCALED_HEIGHT + 1;
    screens[4].byte_pitch = SCREENPITCH;
    screens[4].short_pitch = SCREENPITCH / V_GetModePixelDepth(VID_MODE16);
    screens[4].int_pitch = SCREENPITCH / V_GetModePixelDepth(VID_MODE32);
    // The screen drawn on is in internal RAM, the others wherever the heap puts them
    screens[0].not_on_heap = true;
    screens[0].data = doom_frame;
    lprintf(LO_INFO, "I_SetRes: %dx%d, shown as %dx%d grey\n", SCREENWIDTH, SCREENHEIGHT, MINI12864_WIDTH,
            MINI12864_HEIGHT);
}


void I_UpdateVideoMode(void) {
    V_InitMode(VID_MODE8);
    V_DestroyUnusedTrueColorPalettes();
    V_FreeScreens();
    I_SetRes();
    V_AllocScreens();
    R_InitBuffer(SCREENWIDTH, SCREENHEIGHT);
}


void I_InitGraphics(void) {
    static bool started;
    if (!started) {
        started = true;
        I_UpdateVideoMode();
    }
}


void I_ShutdownGraphics(void) {
}


void I_UpdateNoBlit(void) {
}


void I_StartFrame(void) {
}


int I_StartDisplay(void) {
    return true;
}


void I_EndDisplay(void) {
}


int I_ScreenShot(const char *fname) {
    return 0;
}


// Doom's gamma steps (F11, 0 to 4; PrBoom's default 3), as Doom applies them to each colour of the palette
void I_SetPalette(int pal) {
    int lump = W_GetNumForName("PLAYPAL");
    const byte *palette = (const byte *) W_CacheLumpNum(lump) + pal * 3 * 256;
    const byte *gamma = GAMMATBL_dat + 256 * (usegamma < 0 ? 0 : usegamma > 4 ? 4 : usegamma);
    for (int i = 0; i < 256; i++) {
        const byte *rgb = palette + i * 3;
        unsigned r = gamma[rgb[0]], g = gamma[rgb[1]], b = gamma[rgb[2]];
        doom_grey[i] = (uint8_t) ((r * DOOM_LUMA_R + g * DOOM_LUMA_G + b * DOOM_LUMA_B + 500) / 1000);
    }
    W_UnlockLumpNum(lump);
}


// 256 x 128 indices to 128 x 64 greys: each pixel the mean of its 2 x 2 block's brightness
static IRAM_ATTR void doom_video_shrink(const uint8_t *frame, uint8_t *out) {
    for (int y = 0; y < MINI12864_HEIGHT; y++) {
        const uint8_t *top = frame + (y * 2) * SCREENWIDTH;
        const uint8_t *bottom = top + SCREENWIDTH;
        for (int x = 0; x < MINI12864_WIDTH; x++) {
            unsigned sum = doom_grey[top[0]] + doom_grey[top[1]] + doom_grey[bottom[0]] + doom_grey[bottom[1]];
            *out++ = (uint8_t) ((sum + 2) >> 2);
            top += 2;
            bottom += 2;
        }
    }
}


void I_FinishUpdate(void) {
    int64_t start = esp_timer_get_time();
    if (doom_presented_at != 0) {
        doom_video.engine_us = (uint32_t) (start - doom_presented_at);
    }
    doom_video_shrink(screens[0].data, mini12864_framebuffer());
    doom_hud_draw(mini12864_framebuffer());
    int64_t shrunk = esp_timer_get_time();
    doom_video_lock();
    mini12864_present(MINI12864_MOTION);
    doom_hud_presented();
    doom_video_unlock();
    int64_t end = esp_timer_get_time();
    doom_video.convert_us = (uint32_t) (shrunk - start);
    doom_video.present_us = (uint32_t) (end - shrunk);
    doom_video.frames++;
    doom_presented_at = end;

    doom_second_frames++;
    if (doom_second_at == 0) {
        doom_second_at = end;
        doom_second_frames = 0;
    }
    else if (end - doom_second_at >= 1000000) {
        doom_video.fps_x10 = (uint32_t) ((int64_t) doom_second_frames * 10000000 / (end - doom_second_at));
        doom_second_at = end;
        doom_second_frames = 0;
    }
}
