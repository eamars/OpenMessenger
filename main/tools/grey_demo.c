/*
    The driver's demos (ADR-003): the probes rebuilt on components/mini12864. Each draws into the driver's framebuffer
    and presents; the driver's refresh does the rest, 60 times a second while a picture has grey. A clip is sent over
    the console (`animgif`, tools/grey_probe/anim_send.py), a photo as a clip of one frame (grey_photo.py).
*/
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_heap_caps.h"
#include "esp_timer.h"

#include "frame.h"
#include "grey_demo.h"
#include "mini12864.h"
#include "mini12864_draw.h"

#define DEMO_CLIP_MAX 64
#define DEMO_CLIP_PART_ROWS 16
#define DEMO_CLIP_PARTS (DISPLAY_HEIGHT / DEMO_CLIP_PART_ROWS)

static uint8_t *demo_pixels;        // the driver's framebuffer, while a demo draws
static uint8_t *demo_clip;          // DEMO_CLIP_MAX frames, in PSRAM
static int demo_clip_n;
static grey_demo_result_t demo_last;
static const char *const demo_names[DEMOS] = {"levels", "picture", "clip", "ray"};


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
        uint8_t *row = demo_pixels + y * DISPLAY_WIDTH;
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
            demo_pixels[y * DISPLAY_WIDTH + x] = (uint8_t) ((mortar ? 95.0f : 235.0f) * shade);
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


// --- the run -------------------------------------------------------------------------------------------------------

const char *grey_demo_name(grey_demo_t demo) {
    return demo < DEMOS ? demo_names[demo] : "?";
}


static void demo_draw_levels(void) {
    for (int level = 0; level < MINI12864_LEVELS; level += 1) {
        uint8_t grey = (uint8_t) ((level * 255 + 3) / (MINI12864_LEVELS - 1));
        mini12864_draw_rect(level * 16, 0, 16, DISPLAY_HEIGHT, grey);
    }
}


void grey_demo_run(uint32_t seconds, grey_demo_t demo, bool still, uint32_t rate, grey_demo_take_knob_t take) {
    memset(&demo_last, 0, sizeof(demo_last));
    if ((demo == DEMO_PICTURE || demo == DEMO_CLIP) && demo_clip_n == 0) {
        return;
    }
    demo_pixels = mini12864_framebuffer();
    unsigned flags = still ? MINI12864_STILL : MINI12864_MOTION;
    if (demo == DEMO_LEVELS) {
        flags |= MINI12864_EXACT;
    }
    char what[FRAME_WHAT_MAX];
    snprintf(what, sizeof(what), "demo %s %s", grey_demo_name(demo), still ? "diffuse" : "bayer");
    uint32_t fps = rate > 0 ? rate : 16;
    ray_player_t player = {.x = 2.5f, .y = 5.5f, .angle = 0.0f, .walking = true};
    mini12864_stats_t before;
    mini12864_stats(&before);

    int64_t start = esp_timer_get_time();
    int64_t end = start + (int64_t) seconds * 1000000;
    int64_t last = start;
    int64_t draw_us = 0;
    int64_t present_us = 0;
    uint32_t frames = 0;
    bool back = false;
    int shown_frame = -1;
    bool moving = demo == DEMO_CLIP || demo == DEMO_RAY;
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
        if (!moving && frames > 0) {
            // A still: presented once, then the refresh alone
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        int clip_frame = demo == DEMO_CLIP ? (int) ((uint32_t) (t * (float) fps) % (uint32_t) demo_clip_n) : 0;
        if (demo == DEMO_CLIP && frames > 0 && clip_frame == shown_frame) {
            // The clip's frame is still the one shown: nothing to draw until its time
            vTaskDelay(1);
            continue;
        }
        shown_frame = clip_frame;
        int64_t drawn = esp_timer_get_time();
        switch (demo) {
            case DEMO_LEVELS:
                demo_draw_levels();
                break;
            case DEMO_PICTURE:
                memcpy(demo_pixels, demo_clip, MINI12864_PIXELS);
                break;
            case DEMO_CLIP:
                memcpy(demo_pixels, demo_clip + (size_t) clip_frame * MINI12864_PIXELS, MINI12864_PIXELS);
                break;
            case DEMO_RAY:
            default:
                ray_move(&player, dt);
                ray_draw(&player);
                break;
        }
        int64_t presented = esp_timer_get_time();
        draw_us += presented - drawn;
        // Waits for the refresh while the last picture is not taken yet: the demo is paced by it
        frame_present(what, flags);
        present_us += esp_timer_get_time() - presented;
        frames += 1;
        // A tick's sleep a picture at least, so the lower tasks and the idle task's watchdog are not starved
        vTaskDelay(1);
    }
    int64_t took = esp_timer_get_time() - start;
    mini12864_stats_t after;
    mini12864_stats(&after);
    uint32_t refreshes = after.refreshes - before.refreshes;
    uint32_t presents = after.presents - before.presents;
    demo_last.frames = frames;
    demo_last.hz_x10 = moving ? (uint32_t) ((int64_t) frames * 10000000 / took) : 0;
    demo_last.draw_us = frames > 0 ? (uint32_t) (draw_us / frames) : 0;
    demo_last.present_us = frames > 0 ? (uint32_t) (present_us / frames) : 0;
    demo_last.convert_us = presents > 0 ? (after.present_us_sum - before.present_us_sum) / presents : 0;
    demo_last.refresh_hz_x10 = (uint32_t) ((int64_t) refreshes * 10000000 / took);
    demo_last.refresh_us = refreshes > 0 ? (after.refresh_us_sum - before.refresh_us_sum) / refreshes : 0;
    demo_last.send_us = refreshes > 0 ? (after.send_us_sum - before.send_us_sum) / refreshes : 0;
}


void grey_demo_last(grey_demo_result_t *result) {
    *result = demo_last;
}


static int demo_b64(char c) {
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


bool grey_demo_set_clip(int frame, int part, const char *base64) {
    size_t bytes = DEMO_CLIP_PART_ROWS * DISPLAY_WIDTH;
    if (frame < 0 || frame >= DEMO_CLIP_MAX || part < 0 || part >= DEMO_CLIP_PARTS ||
        strlen(base64) != (bytes + 2) / 3 * 4) {
        return false;
    }
    if (frame == 0 && part == 0) {
        demo_clip_n = 0;
    }
    if (frame != demo_clip_n) {
        return false;
    }
    if (demo_clip == NULL) {
        demo_clip = heap_caps_malloc((size_t) DEMO_CLIP_MAX * MINI12864_PIXELS, MALLOC_CAP_SPIRAM);
        if (demo_clip == NULL) {
            return false;
        }
    }
    uint8_t *out = demo_clip + (size_t) frame * MINI12864_PIXELS + (size_t) part * bytes;
    size_t o = 0;
    for (size_t i = 0; base64[i] != '\0' && o < bytes; i += 4) {
        int a = demo_b64(base64[i]);
        int b = demo_b64(base64[i + 1]);
        int c = base64[i + 2] == '=' ? 0 : demo_b64(base64[i + 2]);
        int d = base64[i + 3] == '=' ? 0 : demo_b64(base64[i + 3]);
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
    if (part == DEMO_CLIP_PARTS - 1) {
        demo_clip_n = frame + 1;
    }
    return true;
}


int grey_demo_clip_frames(void) {
    return demo_clip_n;
}
