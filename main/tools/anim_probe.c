/*
    A probe, not a feature: animation in grey on the one-bit panel, before a driver is designed (the owner,
    2026-11-30). The panel is written 60 times a second (the grey probe's best). A frame of grey (0 dark, 255 bright)
    becomes 8 levels of ink by a dither, ordered (Bayer) or diffused; each pixel then keeps a running remainder,
    lit when it passes 7, so a level k is lit in k of every 7 frames and a pixel whose level changes follows at once
    instead of finishing an old cycle. Demos: a text banner scrolling by fractions of a pixel, a GIF's frames sent over
    the console, and a ray caster drawn live and turned by the knob.
*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_heap_caps.h"
#include "esp_timer.h"

#include "anim_probe.h"
#include "display.h"
#include "font.h"
#include "frame.h"
#include "text.h"

#define ANIM_PIXELS (DISPLAY_WIDTH * DISPLAY_HEIGHT)
#define ANIM_STEPS 7
#define ANIM_HZ 60
#define ANIM_GIF_MAX 64
#define ANIM_GIF_PART_ROWS 16
#define ANIM_GIF_PARTS (DISPLAY_HEIGHT / ANIM_GIF_PART_ROWS)
#define ANIM_TEXT_MAX 256
// The banner's text as drawn at 1 bit: the body face's line, its baseline, then scaled by 2
#define ANIM_SRC_H 16
#define ANIM_SRC_BASE 12
#define ANIM_SCALE 2
#define ANIM_SUPER 4

static const uint8_t anim_bayer[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42}, {48, 16, 56, 24, 50, 18, 58, 26},
    {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
    {3, 35, 11, 43, 1, 33, 9, 41}, {51, 19, 59, 27, 49, 17, 57, 25},
    {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21},
};

static uint8_t anim_grey[ANIM_PIXELS];
static uint8_t anim_level[ANIM_PIXELS];
static uint8_t anim_acc[ANIM_PIXELS];
static int16_t anim_err[2][DISPLAY_WIDTH + 2];
static uint8_t anim_rows[DISPLAY_FRAME_BYTES];

static uint8_t *anim_gif;           // ANIM_GIF_MAX frames, in PSRAM
static int anim_gif_n;
static char anim_text[ANIM_TEXT_MAX] = "Open Messenger \xe5\xbc\x80\xe6\x94\xbe\xe4\xbf\xa1\xe4\xbd\xbf  "
                                       "grey on a one-bit glass, by fractions of a pixel   ";
static anim_probe_result_t anim_last;
static uint8_t anim_tone[256];      // ink before the dither, by the run's gamma


// --- the panel's levels -------------------------------------------------------------------------------------------

// The frame's grey to ink levels 0 (glass) to 7 (lit every frame): the glass is shown bright, so dark is ink
static void anim_dither(anim_dither_t dither) {
    if (dither == ANIM_BAYER) {
        for (int y = 0; y < DISPLAY_HEIGHT; y += 1) {
            for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
                int ink = anim_tone[255 - anim_grey[y * DISPLAY_WIDTH + x]];
                int level = (ink * ANIM_STEPS + anim_bayer[y % 8][x % 8] * 4 + 2) / 255;
                anim_level[y * DISPLAY_WIDTH + x] = (uint8_t) (level > ANIM_STEPS ? ANIM_STEPS : level);
            }
        }
        return;
    }
    memset(anim_err, 0, sizeof(anim_err));
    for (int y = 0; y < DISPLAY_HEIGHT; y += 1) {
        int16_t *here = anim_err[y % 2];
        int16_t *next = anim_err[(y + 1) % 2];
        memset(next, 0, sizeof(anim_err[0]));
        for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
            int want = anim_tone[255 - anim_grey[y * DISPLAY_WIDTH + x]] * ANIM_STEPS + here[x + 1];
            int level = (want + 127) / 255;
            level = level < 0 ? 0 : (level > ANIM_STEPS ? ANIM_STEPS : level);
            int err = want - level * 255;
            here[x + 2] += (int16_t) (err * 7 / 16);
            next[x] += (int16_t) (err * 3 / 16);
            next[x + 1] += (int16_t) (err * 5 / 16);
            next[x + 2] += (int16_t) (err / 16);
            anim_level[y * DISPLAY_WIDTH + x] = (uint8_t) level;
        }
    }
}


// Each pixel's start in the cycle: a Bayer matrix moved off the dither's, so the two patterns do not line up
static void anim_reset_phase(void) {
    for (int y = 0; y < DISPLAY_HEIGHT; y += 1) {
        for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
            anim_acc[y * DISPLAY_WIDTH + x] = (uint8_t) (anim_bayer[(y + 3) % 8][(x + 5) % 8] * ANIM_STEPS / 64);
        }
    }
}


// One frame's bits: each pixel's remainder grows by its level and lights the pixel when it passes a cycle
static void anim_frame_bits(void) {
    memset(anim_rows, 0, sizeof(anim_rows));
    for (int i = 0; i < ANIM_PIXELS; i += 1) {
        int acc = anim_acc[i] + anim_level[i];
        if (acc >= ANIM_STEPS) {
            acc -= ANIM_STEPS;
            anim_rows[i / 8] |= (uint8_t) (0x80u >> (i % 8));
        }
        anim_acc[i] = (uint8_t) acc;
    }
}


// --- the banner ----------------------------------------------------------------------------------------------------

typedef struct {
    uint8_t *grey;      // ANIM_SRC_H * ANIM_SCALE rows of w, bright glass with dark text
    int w;
} anim_strip_t;


static bool anim_src_bit(const uint8_t *src, int src_w, int x, int y) {
    if (x < 0 || x >= src_w || y < 0 || y >= ANIM_SRC_H) {
        return false;
    }
    return (src[y * ((src_w + 7) / 8) + x / 8] >> (7 - x % 8)) & 1;
}


// The text at 1 bit, then scaled by area (ANIM_SUPER samples a side) to a strip of grey, a screen's width of glass
// after it so the loop has a gap
static bool anim_make_strip(anim_strip_t *strip) {
    static uint32_t codes[ANIM_TEXT_MAX];
    size_t n = text_decode(anim_text, strlen(anim_text), codes, ANIM_TEXT_MAX);
    int src_w = text_width(&font_body, codes, n, false);
    int src_bytes = (src_w + 7) / 8 * ANIM_SRC_H;
    uint8_t *src = heap_caps_calloc(1, src_bytes, MALLOC_CAP_SPIRAM);
    strip->w = src_w * ANIM_SCALE + DISPLAY_WIDTH;
    strip->grey = heap_caps_malloc((size_t) strip->w * ANIM_SRC_H * ANIM_SCALE, MALLOC_CAP_SPIRAM);
    if (src == NULL || strip->grey == NULL) {
        free(src);
        free(strip->grey);
        return false;
    }
    int x = 0;
    for (size_t idx = 0; idx < n; idx += 1) {
        font_glyph_t glyph;
        font_glyph(&font_body, codes[idx], &glyph);
        int top = ANIM_SRC_BASE - (glyph.h + glyph.yoff) + 1;
        for (int r = 0; r < glyph.h; r += 1) {
            for (int c = 0; c < glyph.w; c += 1) {
                int at = r * glyph.w + c;
                bool on = glyph.bits == NULL ? (r == 0 || r == glyph.h - 1 || c == 0 || c == glyph.w - 1)
                                             : ((glyph.bits[at / 8] >> (7 - at % 8)) & 1);
                int px = x + glyph.xoff + c;
                int py = top + r;
                if (on && px >= 0 && px < src_w && py >= 0 && py < ANIM_SRC_H) {
                    src[py * ((src_w + 7) / 8) + px / 8] |= (uint8_t) (0x80u >> (px % 8));
                }
            }
        }
        x += glyph.dx;
    }
    int strip_h = ANIM_SRC_H * ANIM_SCALE;
    for (int y = 0; y < strip_h; y += 1) {
        for (int sx = 0; sx < strip->w; sx += 1) {
            int hits = 0;
            for (int j = 0; j < ANIM_SUPER; j += 1) {
                for (int i = 0; i < ANIM_SUPER; i += 1) {
                    int u = (sx * ANIM_SUPER + i) / (ANIM_SCALE * ANIM_SUPER);
                    int v = (y * ANIM_SUPER + j) / (ANIM_SCALE * ANIM_SUPER);
                    hits += anim_src_bit(src, src_w, u, v) ? 1 : 0;
                }
            }
            strip->grey[(size_t) y * strip->w + sx] = (uint8_t) (255 - hits * 255 / (ANIM_SUPER * ANIM_SUPER));
        }
    }
    free(src);
    return true;
}


// The banner at `pos` pixels along the strip: between two columns by their share, or (step) at the nearest whole one
static void anim_draw_banner(const anim_strip_t *strip, float pos, bool step) {
    memset(anim_grey, 255, sizeof(anim_grey));
    int strip_h = ANIM_SRC_H * ANIM_SCALE;
    int top = (DISPLAY_HEIGHT - strip_h) / 2;
    if (step) {
        pos = floorf(pos + 0.5f);
    }
    int whole = (int) floorf(pos);
    int share = (int) ((pos - (float) whole) * 256.0f);
    for (int y = 0; y < strip_h; y += 1) {
        const uint8_t *row = strip->grey + (size_t) y * strip->w;
        uint8_t *out = anim_grey + (top + y) * DISPLAY_WIDTH;
        for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
            int a = row[(whole + x) % strip->w];
            int b = row[(whole + x + 1) % strip->w];
            int v = (a * (256 - share) + b * share) >> 8;
            out[x] = (uint8_t) (step ? (v < 128 ? 0 : 255) : v);
        }
    }
}


// --- the ray caster ------------------------------------------------------------------------------------------------

#define RAY_MAP 16
static const char ray_map[RAY_MAP][RAY_MAP + 1] = {
    "################",
    "#......#.......#",
    "#......#.......#",
    "#..##..#...##..#",
    "#..##......##..#",
    "#..............#",
    "#.....####.....#",
    "####..#..#..####",
    "#.....#..#.....#",
    "#..............#",
    "#..#........#..#",
    "#..#..####..#..#",
    "#..#........#..#",
    "#......##......#",
    "#......##......#",
    "################",
};

typedef struct {
    float x, y, angle;
    bool walking;
} ray_player_t;


static bool ray_wall(float x, float y) {
    int mx = (int) x;
    int my = (int) y;
    return mx < 0 || my < 0 || mx >= RAY_MAP || my >= RAY_MAP || ray_map[my][mx] == '#';
}


// Walls by DDA a column at a time, shaded by distance, bricks on them; a floor of tiles under a dark ceiling
static void ray_draw(const ray_player_t *p) {
    const float half_fov = 0.576f;  // 66 degrees
    const float focal = (DISPLAY_WIDTH / 2) / tanf(half_fov);
    float dir_x = cosf(p->angle);
    float dir_y = sinf(p->angle);
    float plane_x = -dir_y * tanf(half_fov);
    float plane_y = dir_x * tanf(half_fov);
    int horizon = DISPLAY_HEIGHT / 2;

    // Ceiling and floor first; walls over them
    for (int y = 0; y < DISPLAY_HEIGHT; y += 1) {
        uint8_t *row = anim_grey + y * DISPLAY_WIDTH;
        if (y < horizon) {
            memset(row, (uint8_t) (30 + y), DISPLAY_WIDTH);
            continue;
        }
        float dist = focal * 0.5f / ((float) (y - horizon) + 0.5f);
        float shade = 1.0f / (1.0f + dist * 0.35f);
        float lx = p->x + dist * (dir_x - plane_x);
        float ly = p->y + dist * (dir_y - plane_y);
        float step_x = dist * 2.0f * plane_x / DISPLAY_WIDTH;
        float step_y = dist * 2.0f * plane_y / DISPLAY_WIDTH;
        for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
            bool odd = (((int) floorf(lx) + (int) floorf(ly)) & 1) != 0;
            row[x] = (uint8_t) ((odd ? 150.0f : 210.0f) * shade);
            lx += step_x;
            ly += step_y;
        }
    }

    for (int x = 0; x < DISPLAY_WIDTH; x += 1) {
        float cam = 2.0f * ((float) x + 0.5f) / DISPLAY_WIDTH - 1.0f;
        float rx = dir_x + plane_x * cam;
        float ry = dir_y + plane_y * cam;
        int mx = (int) p->x;
        int my = (int) p->y;
        float ddx = fabsf(1.0f / rx);
        float ddy = fabsf(1.0f / ry);
        int sx = rx < 0 ? -1 : 1;
        int sy = ry < 0 ? -1 : 1;
        float side_x = rx < 0 ? (p->x - mx) * ddx : (mx + 1.0f - p->x) * ddx;
        float side_y = ry < 0 ? (p->y - my) * ddy : (my + 1.0f - p->y) * ddy;
        int side = 0;
        for (int guard = 0; guard < 64; guard += 1) {
            if (side_x < side_y) {
                side_x += ddx;
                mx += sx;
                side = 0;
            }
            else {
                side_y += ddy;
                my += sy;
                side = 1;
            }
            if (mx < 0 || my < 0 || mx >= RAY_MAP || my >= RAY_MAP || ray_map[my][mx] == '#') {
                break;
            }
        }
        float dist = side == 0 ? side_x - ddx : side_y - ddy;
        if (dist < 0.05f) {
            dist = 0.05f;
        }
        float u = side == 0 ? p->y + dist * ry : p->x + dist * rx;
        u -= floorf(u);
        float height = focal / dist;
        float top = horizon - height / 2;
        float shade = (side == 0 ? 1.0f : 0.72f) / (1.0f + dist * 0.3f);
        int y0 = (int) ceilf(top);
        int y1 = (int) floorf(top + height);
        for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < DISPLAY_HEIGHT; y += 1) {
            float v = ((float) y + 0.5f - top) / height;
            int course = (int) (v * 4.0f);
            float bu = u * 2.0f + ((course & 1) ? 0.5f : 0.0f);
            bool mortar = (v * 4.0f - (float) course) < 0.14f || (bu - floorf(bu)) < 0.07f;
            anim_grey[y * DISPLAY_WIDTH + x] = (uint8_t) ((mortar ? 95.0f : 235.0f) * shade);
        }
    }
}


static void ray_move(ray_player_t *p, float dt) {
    if (!p->walking) {
        return;
    }
    float speed = 1.4f * dt;
    float nx = p->x + cosf(p->angle) * speed;
    float ny = p->y + sinf(p->angle) * speed;
    float ahead_x = p->x + cosf(p->angle) * 0.6f;
    float ahead_y = p->y + sinf(p->angle) * 0.6f;
    if (ray_wall(ahead_x, ahead_y)) {
        p->angle += 1.6f * dt;  // a wall ahead: turn until clear
        return;
    }
    if (!ray_wall(nx, p->y)) {
        p->x = nx;
    }
    if (!ray_wall(p->x, ny)) {
        p->y = ny;
    }
}


// --- the contrast calibration -----------------------------------------------------------------------------------

// Text in one grey, as text_draw places it, clipped to the panel
static int anim_label(const font_t *font, int x, int base, const char *utf8, uint8_t grey) {
    uint32_t codes[48];
    size_t n = text_decode(utf8, strlen(utf8), codes, 48);
    int start = x;
    for (size_t idx = 0; idx < n; idx += 1) {
        font_glyph_t glyph;
        font_glyph(font, codes[idx], &glyph);
        int top = base - (glyph.h + glyph.yoff) + 1;
        for (int r = 0; r < glyph.h; r += 1) {
            for (int c = 0; c < glyph.w; c += 1) {
                int at = r * glyph.w + c;
                bool on = glyph.bits != NULL && ((glyph.bits[at / 8] >> (7 - at % 8)) & 1);
                int px = x + glyph.xoff + c;
                int py = top + r;
                if (on && px >= 0 && px < DISPLAY_WIDTH && py >= 0 && py < DISPLAY_HEIGHT) {
                    anim_grey[py * DISPLAY_WIDTH + px] = grey;
                }
            }
        }
        x += glyph.dx;
    }
    return x - start;
}


static void anim_rect(int x, int y, int w, int h, uint8_t grey) {
    for (int r = y; r < y + h; r += 1) {
        memset(anim_grey + r * DISPLAY_WIDTH + x, grey, (size_t) w);
    }
}


// A level's grey: the dither gives it back exactly (k sevenths of ink)
static uint8_t anim_level_grey(int level) {
    return (uint8_t) (255 - level * 255 / ANIM_STEPS);
}


static void anim_circle(int cx, int cy, int radius, uint8_t grey) {
    for (int y = -radius; y <= radius; y += 1) {
        for (int x = -radius; x <= radius; x += 1) {
            if (x * x + y * y <= radius * radius) {
                anim_grey[(cy + y) * DISPLAY_WIDTH + cx + x] = grey;
            }
        }
    }
}


// The screen: two marks one level off their ground (black, and the glass), the eight levels, the slider in the idle
// clock's cells (a cell is four steps of contrast), the value
static void anim_draw_contrast(int contrast) {
    const uint8_t glass = anim_level_grey(0);
    const uint8_t black = anim_level_grey(ANIM_STEPS);
    memset(anim_grey, glass, sizeof(anim_grey));
    anim_label(&font_menu, 2, 8, "Both circles just visible", black);

    anim_rect(2, 11, 60, 24, black);
    anim_circle(32, 23, 8, anim_level_grey(ANIM_STEPS - 1));
    anim_rect(66, 11, 60, 1, black);
    anim_rect(66, 34, 60, 1, black);
    anim_rect(66, 11, 1, 24, black);
    anim_rect(125, 11, 1, 24, black);
    anim_circle(96, 23, 8, anim_level_grey(1));

    for (int level = 0; level <= ANIM_STEPS; level += 1) {
        anim_rect(level * 16, 37, 16, 8, anim_level_grey(level));
    }

    const int cells = 16;
    const int cell = 5;
    const int gap = 2;
    int x = 2;
    for (int idx = 0; idx < cells; idx += 1) {
        if (idx * 4 < contrast) {
            anim_rect(x, 47, cell, 7, black);
        }
        else {
            anim_rect(x, 47, cell, 1, black);
            anim_rect(x, 53, cell, 1, black);
            anim_rect(x, 47, 1, 7, black);
            anim_rect(x + cell - 1, 47, 1, 7, black);
        }
        x += cell + gap;
    }
    char value[8];
    snprintf(value, sizeof(value), "%d", contrast);
    anim_label(&font_menu_bold, 116, 54, value, black);
    anim_label(&font_menu, 2, 63, "Turn: set  Click: keep  Back: undo", black);
}


// --- the run -------------------------------------------------------------------------------------------------------

void anim_probe_run(uint32_t seconds, anim_demo_t demo, anim_dither_t dither, uint32_t rate, uint32_t gamma_x100,
                    anim_take_knob_t take) {
    float gamma = gamma_x100 > 0 ? (float) gamma_x100 / 100.0f : 1.0f;
    for (int ink = 0; ink < 256; ink += 1) {
        anim_tone[ink] = (uint8_t) (255.0f * powf((float) ink / 255.0f, gamma) + 0.5f);
    }
    anim_strip_t strip = {0};
    if ((demo == ANIM_BANNER || demo == ANIM_BANNER_STEP) && !anim_make_strip(&strip)) {
        memset(&anim_last, 0, sizeof(anim_last));
        return;
    }
    if (demo == ANIM_GIF && anim_gif_n == 0) {
        memset(&anim_last, 0, sizeof(anim_last));
        return;
    }
    float speed = rate > 0 ? (float) rate : 15.0f;
    uint32_t gif_fps = rate > 0 ? rate : 16;
    ray_player_t player = {.x = 2.5f, .y = 5.5f, .angle = 0.0f, .walking = true};
    int contrast_was = display_contrast();
    int contrast = contrast_was;
    bool kept = false;

    anim_reset_phase();
    int64_t period = 1000000 / ANIM_HZ;
    int64_t start = esp_timer_get_time();
    int64_t end = start + (int64_t) seconds * 1000000;
    int64_t next = start;
    int64_t last = start;
    int64_t render_us = 0;
    int64_t send_us = 0;
    uint32_t f = 0;
    bool back = false;
    while (!back && esp_timer_get_time() < end) {
        int64_t now = esp_timer_get_time();
        float t = (float) (now - start) / 1e6f;
        float dt = (float) (now - last) / 1e6f;
        last = now;
        knob_event_t event;
        while (take != NULL && take(&event)) {
            if (event == KNOB_BACK) {
                back = true;
            }
            else if (demo == ANIM_CONTRAST && event == KNOB_CLICK) {
                kept = true;
                back = true;
            }
            else if (demo == ANIM_CONTRAST) {
                contrast += event == KNOB_CW ? 1 : -1;
                contrast = contrast < 0 ? 0 : (contrast > 63 ? 63 : contrast);
                display_set_contrast((uint8_t) contrast);
            }
            else if (event == KNOB_CW) {
                player.angle += 0.2f;
            }
            else if (event == KNOB_CCW) {
                player.angle -= 0.2f;
            }
            else {
                player.walking = !player.walking;
            }
        }

        int64_t before = esp_timer_get_time();
        switch (demo) {
            case ANIM_BANNER:
            case ANIM_BANNER_STEP:
                anim_draw_banner(&strip, fmodf(t * speed, (float) strip.w), demo == ANIM_BANNER_STEP);
                break;
            case ANIM_GIF:
                memcpy(anim_grey, anim_gif + (size_t) ((uint32_t) (t * (float) gif_fps) % anim_gif_n) * ANIM_PIXELS,
                       ANIM_PIXELS);
                break;
            case ANIM_RAY:
                ray_move(&player, dt);
                ray_draw(&player);
                break;
            case ANIM_CONTRAST:
                anim_draw_contrast(contrast);
                break;
        }
        anim_dither(dither);
        anim_frame_bits();
        int64_t sent = esp_timer_get_time();
        render_us += sent - before;
        display_send_pages(anim_rows, DISPLAY_ALL_PAGES);
        send_us += esp_timer_get_time() - sent;
        f += 1;

        next += period;
        // At least a tick's sleep a frame, so the lower tasks and the idle task's watchdog are not starved
        int64_t wait = next - esp_timer_get_time();
        TickType_t ticks = wait > 0 ? pdMS_TO_TICKS(wait / 1000) : 0;
        vTaskDelay(ticks > 0 ? ticks : 1);
    }
    int64_t took = esp_timer_get_time() - start;
    anim_last.frames = f;
    anim_last.hz_x10 = (uint32_t) ((int64_t) f * 10000000 / took);
    anim_last.render_us = f > 0 ? (uint32_t) (render_us / f) : 0;
    anim_last.send_us = f > 0 ? (uint32_t) (send_us / f) : 0;
    if (demo == ANIM_CONTRAST && !kept) {
        display_set_contrast((uint8_t) contrast_was);
    }
    anim_last.contrast = display_contrast();
    free(strip.grey);
    frame_copy(anim_rows, NULL, NULL);
    display_send_pages(anim_rows, DISPLAY_ALL_PAGES);
}


void anim_probe_last(anim_probe_result_t *result) {
    *result = anim_last;
}


bool anim_probe_set_text(const char *utf8) {
    if (utf8 == NULL || strlen(utf8) >= ANIM_TEXT_MAX - 4 || !text_is_utf8(utf8, strlen(utf8))) {
        return false;
    }
    snprintf(anim_text, sizeof(anim_text), "%s   ", utf8);
    return true;
}


static int anim_b64(char c) {
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9') {
        return c - '0' + 52;
    }
    return c == '+' ? 62 : (c == '/' ? 63 : -1);
}


bool anim_probe_set_gif(int frame, int part, const char *base64) {
    size_t bytes = ANIM_GIF_PART_ROWS * DISPLAY_WIDTH;
    if (frame < 0 || frame >= ANIM_GIF_MAX || part < 0 || part >= ANIM_GIF_PARTS ||
        strlen(base64) != (bytes + 2) / 3 * 4) {
        return false;
    }
    if (frame == 0 && part == 0) {
        anim_gif_n = 0;
    }
    if (frame != anim_gif_n) {
        return false;
    }
    if (anim_gif == NULL) {
        anim_gif = heap_caps_malloc((size_t) ANIM_GIF_MAX * ANIM_PIXELS, MALLOC_CAP_SPIRAM);
        if (anim_gif == NULL) {
            return false;
        }
    }
    uint8_t *out = anim_gif + (size_t) frame * ANIM_PIXELS + (size_t) part * bytes;
    size_t o = 0;
    for (size_t i = 0; base64[i] != '\0' && o < bytes; i += 4) {
        int a = anim_b64(base64[i]);
        int b = anim_b64(base64[i + 1]);
        int c = base64[i + 2] == '=' ? 0 : anim_b64(base64[i + 2]);
        int d = base64[i + 3] == '=' ? 0 : anim_b64(base64[i + 3]);
        if (a < 0 || b < 0 || c < 0 || d < 0) {
            return false;
        }
        uint32_t n = (uint32_t) (a << 18 | b << 12 | c << 6 | d);
        out[o++] = (uint8_t) (n >> 16);
        if (o < bytes) {
            out[o++] = (uint8_t) (n >> 8);
        }
        if (o < bytes) {
            out[o++] = (uint8_t) n;
        }
    }
    if (part == ANIM_GIF_PARTS - 1) {
        anim_gif_n = frame + 1;
    }
    return true;
}


int anim_probe_gif_frames(void) {
    return anim_gif_n;
}
