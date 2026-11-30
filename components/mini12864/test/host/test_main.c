/*
    The driver's core on the PC (ADR-003), against an emulated panel: what the refresh leaves on the UC1701's memory.
    A wrong level would not show in a snap (a snap is the picture as drawn), only on the glass, so it is checked here:
    each pixel lit in as many of 7 frames as its level, a still picture sent once, its changed pages only.

    Built and run by run_host_tests.ps1, or any C compiler:  cmake -B build && cmake --build build && build/test
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mini12864.h"
#include "mini12864_draw.h"
#include "port_host.h"

static int failures;

#define CHECK(cond, ...)                                                                                              \
    do {                                                                                                              \
        if (!(cond)) {                                                                                                \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                               \
            printf(__VA_ARGS__);                                                                                      \
            printf("\n");                                                                                             \
            failures += 1;                                                                                            \
        }                                                                                                             \
    } while (0)

static int first_column;


// A pixel as the panel holds it: lit (the glass shown light) or not
static int panel_lit(int x, int y) {
    return (host_panel.memory[y / 8][first_column + x] >> (y % 8)) & 1;
}


static uint8_t level_grey(int level) {
    return (uint8_t) ((level * 255 + 3) / 7);
}


// Refreshes until a new picture is taken: the first refresh after a present
static void refresh_once(void) {
    mini12864_refresh();
}


static void test_start(void) {
    for (int y = 0; y < MINI12864_HEIGHT; y += 1) {
        for (int x = 0; x < MINI12864_WIDTH; x += 1) {
            CHECK(panel_lit(x, y), "at the start (%d, %d) is not the glass", x, y);
        }
    }
    CHECK(host_panel.contrast == MINI12864_DEFAULT_CONTRAST, "contrast %u at the start", host_panel.contrast);
    CHECK(!host_panel.inverted, "the panel inverted by its own command");
}


static void test_mono(void) {
    mini12864_draw_fill(MINI12864_GLASS);
    mini12864_draw_rect(10, 10, 20, 20, MINI12864_BLACK);
    int written = host_panel.pages_written;
    mini12864_present(MINI12864_MOTION);
    refresh_once();
    // Rows 10 to 29: pages 1 to 3 changed, the rest not sent
    CHECK(host_panel.pages_written - written == 3, "%d pages sent for a rectangle in 3", host_panel.pages_written - written);
    for (int y = 0; y < MINI12864_HEIGHT; y += 1) {
        for (int x = 0; x < MINI12864_WIDTH; x += 1) {
            int black = x >= 10 && x < 30 && y >= 10 && y < 30;
            CHECK(panel_lit(x, y) == !black, "one bit: (%d, %d) lit %d", x, y, panel_lit(x, y));
        }
    }
    written = host_panel.pages_written;
    refresh_once();
    refresh_once();
    CHECK(host_panel.pages_written == written, "a still picture sent again: %d pages", host_panel.pages_written - written);
#if MINI12864_DOUBLE_BUFFER
    mini12864_stats_t before;
    mini12864_stats(&before);
    mini12864_present(MINI12864_MOTION);
    mini12864_stats_t after;
    mini12864_stats(&after);
    CHECK(after.presents == before.presents, "the same picture presented again was converted again");
#endif
}


static void test_negative(void) {
    mini12864_set_negative(true);
    mini12864_present(MINI12864_MOTION);
    refresh_once();
    CHECK(panel_lit(15, 15) && !panel_lit(0, 0), "negative: black not lit, or the glass lit");
    mini12864_set_negative(false);
    mini12864_present(MINI12864_MOTION);
    refresh_once();
    CHECK(!panel_lit(15, 15) && panel_lit(0, 0), "negative undone");
}


// Every pixel at its own level: over 7 refreshes, lit in as many frames as its level
#if MINI12864_GREY
static void test_levels(void) {
    for (int y = 0; y < MINI12864_HEIGHT; y += 1) {
        for (int x = 0; x < MINI12864_WIDTH; x += 1) {
            mini12864_draw_pixel(x, y, level_grey((x * 7 + y * 3) % 8));
        }
    }
    mini12864_present(MINI12864_MOTION | MINI12864_EXACT);
    static int lit[MINI12864_HEIGHT][MINI12864_WIDTH];
    memset(lit, 0, sizeof(lit));
    for (int frame = 0; frame < MINI12864_FRAMES; frame += 1) {
        refresh_once();
        for (int y = 0; y < MINI12864_HEIGHT; y += 1) {
            for (int x = 0; x < MINI12864_WIDTH; x += 1) {
                lit[y][x] += panel_lit(x, y);
            }
        }
    }
    int wrong = 0;
    for (int y = 0; y < MINI12864_HEIGHT; y += 1) {
        for (int x = 0; x < MINI12864_WIDTH; x += 1) {
            wrong += lit[y][x] != (x * 7 + y * 3) % 8;
        }
    }
    CHECK(wrong == 0, "%d pixels not lit in as many frames as their level", wrong);
    mini12864_stats_t stats;
    mini12864_stats(&stats);
    CHECK(stats.grey, "a picture of levels not sent as grey");
}


// A grey all over, through the tone curve at gamma 1 (a straight line): its share of frames lit is its grey
static void test_mean(unsigned flags, const char *name) {
    mini12864_settings_t settings = {.contrast = MINI12864_DEFAULT_CONTRAST, .gamma_x100 = 100};
    mini12864_set_settings(&settings);
    for (int grey = 32; grey < 256; grey += 64) {
        mini12864_draw_fill((uint8_t) grey);
        mini12864_present(flags);
        long total = 0;
        for (int frame = 0; frame < MINI12864_FRAMES; frame += 1) {
            refresh_once();
            for (int y = 0; y < MINI12864_HEIGHT; y += 1) {
                for (int x = 0; x < MINI12864_WIDTH; x += 1) {
                    total += panel_lit(x, y);
                }
            }
        }
        double share = (double) total / (MINI12864_FRAMES * MINI12864_PIXELS);
        double want = grey / 255.0;
        CHECK(share > want - 0.01 && share < want + 0.01, "%s: grey %d lit %.3f of the time, %.3f wanted", name, grey,
              share, want);
    }
    settings.gamma_x100 = MINI12864_DEFAULT_GAMMA;
    mini12864_set_settings(&settings);
}


#endif


static void test_flip_and_contrast(void) {
    mini12864_draw_fill(MINI12864_GLASS);
    mini12864_draw_pixel(0, 0, MINI12864_BLACK);
    mini12864_present(MINI12864_MOTION);
    mini12864_set_flipped(true);
    mini12864_settings_t settings = {.contrast = 40, .gamma_x100 = MINI12864_DEFAULT_GAMMA};
    mini12864_set_settings(&settings);
    int written = host_panel.pages_written;
    refresh_once();
    CHECK(host_panel.columns_reversed, "flipped: the columns not reversed");
    CHECK(host_panel.contrast == 40, "the contrast %u, 40 set", host_panel.contrast);
    CHECK(host_panel.pages_written - written == 8, "flipped: %d pages sent, all 8 wanted",
          host_panel.pages_written - written);
    first_column = 4;
    CHECK(!panel_lit(0, 0) && panel_lit(1, 0), "flipped: the picture not at the fifth column");
    mini12864_set_flipped(false);
    refresh_once();
    first_column = 0;
    CHECK(!host_panel.columns_reversed && !panel_lit(0, 0), "flipped back");
}


int main(void) {
    if (!mini12864_init(NULL, false)) {
        printf("FAIL mini12864_init\n");
        return 1;
    }
    refresh_once();
    test_start();
    test_mono();
    test_negative();
#if MINI12864_GREY
    test_levels();
    test_mean(MINI12864_MOTION, "ordered");
    test_mean(MINI12864_STILL, "diffused");
#endif
    test_flip_and_contrast();
    printf(failures == 0 ? "PASS\n" : "FAIL %d\n", failures);
    return failures == 0 ? 0 : 1;
}
