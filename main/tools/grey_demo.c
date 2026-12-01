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

#include "board.h"
#include "font.h"
#include "frame.h"
#include "grey_demo.h"
#include "mini12864.h"
#include "mini12864_draw.h"
#include "text.h"

#define DEMO_CLIP_MAX 64
#define DEMO_CLIP_PART_ROWS 16
#define DEMO_CLIP_PARTS (DISPLAY_HEIGHT / DEMO_CLIP_PART_ROWS)

static uint8_t *demo_pixels;        // the driver's framebuffer, while a demo draws
static uint8_t *demo_clip;          // DEMO_CLIP_MAX frames, in PSRAM
static int demo_clip_n;
static grey_demo_result_t demo_last;
static const char *const demo_names[DEMOS] = {"levels", "picture", "clip", "ray", "fields", "colour"};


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


// Colour by fields, a probe: the backlight red and blue in turn, the right half lit in the red fields only and the left
// in the blue. A glass that follows a field shows the halves red and blue; one that averages shows both the same purple.
// Each field's picture is sent before its colour is lit: the colour changes once the refresh has sent its pages.
static uint32_t demo_fields(int64_t end, uint32_t rate, grey_demo_take_knob_t take, const char *what) {
    uint32_t backlight, knob1, knob2;
    board_leds_get(&backlight, &knob1, &knob2);
    int64_t field_us = 1000000 / rate;
    int64_t next = esp_timer_get_time();
    uint32_t fields = 0;
    bool back = false;
    while (!back && esp_timer_get_time() < end) {
        bool red = (fields & 1u) == 0;
        for (int y = 0; y < DISPLAY_HEIGHT; y++) {
            for (int x = 0; x < DISPLAY_WIDTH; x++) {
                demo_pixels[y * DISPLAY_WIDTH + x] = (x >= DISPLAY_WIDTH / 2) == red ? MINI12864_GLASS : MINI12864_BLACK;
            }
        }
        mini12864_stats_t stats;
        mini12864_stats(&stats);
        uint32_t sent = stats.refreshes;
        frame_present(what, MINI12864_EXACT);
        do {
            vTaskDelay(1);
            mini12864_stats(&stats);
        } while (stats.refreshes == sent);
        board_leds_set(red ? 0xff0000 : 0x0000ff, knob1, knob2);
        fields += 1;
        next += field_us;
        while (!back && esp_timer_get_time() < next) {
            knob_event_t event;
            while (take != NULL && take(&event)) {
                back = back || event == KNOB_BACK;
            }
            vTaskDelay(1);
        }
    }
    board_leds_set(backlight, knob1, knob2);
    return fields;
}


// The colour calibration page, a probe (`demo <s> colour`): the backlight lit in each colour in turn, a field each, the
// panel showing each field's own picture. A bar for each colour, its letter in it, lit in its colour's field only; under
// them the settings, lit in every field. The knob: a turn changes the setting focused, a click focuses the next, Back
// leaves. What a person sees reports whether the glass keeps the colours apart. Each colour has its own time (how many
// fields it stays lit) and level (its LED's brightness, 0 to 15), as the eye and the LED's channels are not equal.
#define COLOUR_BARS_H 42
#define COLOUR_LINE_H 11
#define COLOUR_SETTINGS 10      // the rate, the gap, the colours, the order, then each colour's time and level
#define COLOUR_TIME_MAX 4
#define COLOUR_LEVEL_MAX 15
#define COLOUR_LEVEL_STEP 17    // a level's step of the LED's 255

static const uint8_t colour_rates[] = {2, 4, 6, 10, 12, 15, 20, 30, 60};     // fields a second: 60's divisors
#define COLOUR_RATES (sizeof(colour_rates) / sizeof(colour_rates[0]))
#define COLOUR_GAP_MAX_MS 12
// The colours shown in turn, as indices into "RGB"
static const char *const colour_sets[] = {"RB", "RGB", "RG", "GB"};
#define COLOUR_SETS (sizeof(colour_sets) / sizeof(colour_sets[0]))
// Where the backlight takes each colour: "RGB" as sent; "GRB" red and green swapped; and so on
static const char *const colour_orders[] = {"RGB", "GRB", "RBG", "BGR", "GBR", "BRG"};
#define COLOUR_ORDERS (sizeof(colour_orders) / sizeof(colour_orders[0]))

typedef struct {
    int rate;       // index into colour_rates
    int gap_ms;     // the backlight dark after a field's picture is sent, before its colour is lit
    int set;        // index into colour_sets
    int order;      // index into colour_orders
    int time[3];    // red's, green's and blue's fields lit in turn, 1 to COLOUR_TIME_MAX
    int level[3];   // their LED's brightness, 0 to COLOUR_LEVEL_MAX
    int focus;      // 0 rate, 1 gap, 2 colours, 3 order, then red's time and level, green's, blue's
} colour_page_t;


// A colour's index in "RGB"
static int colour_index(char colour) {
    return colour == 'R' ? 0 : colour == 'G' ? 1 : 2;
}


// A colour ('R', 'G' or 'B') at its level as the backlight's 0xRRGGBB, through the order: the channel that shows it
static uint32_t colour_backlight(char colour, const char *order, int level) {
    static const int shift[3] = {16, 8, 0};
    const char *at = strchr(order, colour);
    return at != NULL ? (uint32_t) (level * COLOUR_LEVEL_STEP) << shift[at - order] : 0;
}


// A face's capitals' height: its "0"
static int colour_cap(const font_t *font) {
    return font->zero.h + font->zero.yoff;
}


static int colour_width(const font_t *font, const char *utf8) {
    uint32_t codes[32];
    size_t n = text_decode(utf8, strlen(utf8), codes, sizeof(codes) / sizeof(codes[0]));
    return text_width(font, codes, n, false);
}


// A setting's words at x on a line, in reverse when focused: their width
static int colour_item(int x, int top, const char *words, bool focused) {
    int w = colour_width(&font_menu, words) + 4;
    if (focused) {
        mini12864_draw_rect(x, top, w, COLOUR_LINE_H, MINI12864_BLACK);
    }
    text_draw_pixels(&font_menu, x + 2, top + colour_cap(&font_menu) + 1, words,
                     focused ? MINI12864_GLASS : MINI12864_BLACK);
    return w;
}


static void colour_draw(const colour_page_t *page, int field) {
    const char *set = colour_sets[page->set];
    int n = (int) strlen(set);
    mini12864_draw_fill(MINI12864_GLASS);
    for (int bar = 0; bar < n; bar++) {
        int x0 = bar * DISPLAY_WIDTH / n;
        int x1 = (bar + 1) * DISPLAY_WIDTH / n;
        mini12864_draw_rect(x0, 0, x1 - x0, COLOUR_BARS_H, bar == field ? MINI12864_GLASS : MINI12864_BLACK);
        char letter[2] = {set[bar], '\0'};
        int w = colour_width(&font_menu_bold, letter);
        text_draw_pixels(&font_menu_bold, (x0 + x1 - w) / 2, COLOUR_BARS_H / 2 + colour_cap(&font_menu_bold) / 2,
                         letter, bar == field ? MINI12864_BLACK : MINI12864_GLASS);
    }
    char words[24];
    int top = COLOUR_BARS_H;
    int x = 0;
    snprintf(words, sizeof(words), "%u/s", colour_rates[page->rate]);
    x += colour_item(x, top, words, page->focus == 0) + 1;
    snprintf(words, sizeof(words), "gap %d", page->gap_ms);
    x += colour_item(x, top, words, page->focus == 1) + 1;
    x += colour_item(x, top, set, page->focus == 2) + 1;
    snprintf(words, sizeof(words), "order %s", colour_orders[page->order]);
    colour_item(x, top, words, page->focus == 3);
    // Each colour's time (its letter and fields) and level
    top += COLOUR_LINE_H;
    x = 0;
    for (int c = 0; c < 3; c++) {
        snprintf(words, sizeof(words), "%c%d", "RGB"[c], page->time[c]);
        x += colour_item(x, top, words, page->focus == 4 + 2 * c);
        snprintf(words, sizeof(words), "%d", page->level[c]);
        x += colour_item(x, top, words, page->focus == 5 + 2 * c) + 3;
    }
}


static int colour_clamp(int value, int low, int high) {
    return value < low ? low : value > high ? high : value;
}


static void colour_turn(colour_page_t *page, int step) {
    switch (page->focus) {
        case 0:
            page->rate = (page->rate + step + (int) COLOUR_RATES) % (int) COLOUR_RATES;
            break;
        case 1:
            page->gap_ms = colour_clamp(page->gap_ms + step, 0, COLOUR_GAP_MAX_MS);
            break;
        case 2:
            page->set = (page->set + step + (int) COLOUR_SETS) % (int) COLOUR_SETS;
            break;
        case 3:
            page->order = (page->order + step + (int) COLOUR_ORDERS) % (int) COLOUR_ORDERS;
            break;
        default: {
            int c = (page->focus - 4) / 2;
            if ((page->focus - 4) % 2 == 0) {
                page->time[c] = colour_clamp(page->time[c] + step, 1, COLOUR_TIME_MAX);
            }
            else {
                page->level[c] = colour_clamp(page->level[c] + step, 0, COLOUR_LEVEL_MAX);
            }
            break;
        }
    }
}


// The knob's events waiting: Back ends the page
static void colour_keys(colour_page_t *page, grey_demo_take_knob_t take, bool *back) {
    knob_event_t event;
    while (take != NULL && take(&event)) {
        if (event == KNOB_BACK) {
            *back = true;
        }
        else if (event == KNOB_CLICK) {
            page->focus = (page->focus + 1) % COLOUR_SETTINGS;
        }
        else {
            colour_turn(page, event == KNOB_CW ? 1 : -1);
        }
    }
}


static uint32_t demo_colour(int64_t end, grey_demo_take_knob_t take) {
    static colour_page_t page = {.rate = 8, .gap_ms = 0, .set = 0, .order = 1, .time = {1, 1, 1},
                                 .level = {COLOUR_LEVEL_MAX, COLOUR_LEVEL_MAX, COLOUR_LEVEL_MAX}, .focus = 0};
    uint32_t backlight, knob1, knob2;
    board_leds_get(&backlight, &knob1, &knob2);
    page.focus = 0;
    int64_t field_start = esp_timer_get_time();
    uint32_t fields = 0;
    int field = 0;
    bool back = false;
    colour_page_t reported = page;
    while (!back && esp_timer_get_time() < end) {
        colour_keys(&page, take, &back);
        const char *set = colour_sets[page.set];
        field %= (int) strlen(set);
        reported.focus = page.focus;
        if (fields == 0 || memcmp(&page, &reported, sizeof(page)) != 0) {
            // Each change on the console, so the run started from the PC can say what was settled on
            printf("@colour rate=%u gap=%d colours=%s order=%s time=%d,%d,%d level=%d,%d,%d\n",
                   colour_rates[page.rate], page.gap_ms, set, colour_orders[page.order], page.time[0], page.time[1],
                   page.time[2], page.level[0], page.level[1], page.level[2]);
            reported = page;
        }
        if (page.gap_ms > 0) {
            board_leds_set(0, knob1, knob2);
        }
        colour_draw(&page, field);
        char what[FRAME_WHAT_MAX];
        snprintf(what, sizeof(what), "colour rate=%u gap=%d colours=%s order=%s focus=%d", colour_rates[page.rate],
                 page.gap_ms, set, colour_orders[page.order], page.focus);
        mini12864_stats_t stats;
        mini12864_stats(&stats);
        uint32_t sent = stats.refreshes;
        frame_present(what, MINI12864_EXACT);
        do {
            vTaskDelay(1);
            mini12864_stats(&stats);
        } while (stats.refreshes == sent);
        if (page.gap_ms > 0) {
            vTaskDelay(pdMS_TO_TICKS(page.gap_ms));
        }
        int c = colour_index(set[field]);
        board_leds_set(colour_backlight(set[field], colour_orders[page.order], page.level[c]), knob1, knob2);
        fields += 1;
        field += 1;
        field_start += (int64_t) page.time[c] * 1000000 / colour_rates[page.rate];
        int64_t now = esp_timer_get_time();
        if (field_start < now - 100000) {
            field_start = now;      // a rate changed down, or a stall: start the count again rather than race
        }
        while (!back && esp_timer_get_time() < field_start) {
            colour_keys(&page, take, &back);
            vTaskDelay(1);
        }
    }
    board_leds_set(backlight, knob1, knob2);
    return fields;
}


void grey_demo_run(uint32_t seconds, grey_demo_t demo, bool still, uint32_t rate, grey_demo_take_knob_t take) {
    memset(&demo_last, 0, sizeof(demo_last));
    if (demo == DEMO_COLOUR) {
        demo_pixels = mini12864_framebuffer();
        int64_t start = esp_timer_get_time();
        demo_last.frames = demo_colour(start + (int64_t) seconds * 1000000, take);
        demo_last.hz_x10 = (uint32_t) ((int64_t) demo_last.frames * 10000000 / (esp_timer_get_time() - start));
        return;
    }
    if (demo == DEMO_FIELDS) {
        demo_pixels = mini12864_framebuffer();
        uint32_t fps = rate > 0 ? rate : 16;
        int64_t start = esp_timer_get_time();
        demo_last.frames = demo_fields(start + (int64_t) seconds * 1000000, fps, take, "demo fields");
        demo_last.hz_x10 = (uint32_t) ((int64_t) demo_last.frames * 10000000 / (esp_timer_get_time() - start));
        return;
    }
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
