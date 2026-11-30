/*
    The driver's core: the buffers, present, and the refresh. Plain C; the chip is the port's (mini12864_port.h).

    Present turns a picture into frames once: the tone curve, a dither to 8 levels, then the 7 frames of the cycle in
    the panel's page order (1 KB each). There are two sets of frames: the refresh sends from one while present fills
    the other, and takes the new one at its next turn. A second present before that waits, so a set is never filled
    while it is sent. A picture with no grey is one frame, and the refresh sends only the pages that differ from what
    the panel holds: a black-and-white screen is sent once and then nothing, as before the driver.
*/
#include <string.h>

#include "mini12864.h"
#include "mini12864_port.h"
#include "mini12864_priv.h"

#if MINI12864_GREY
#define MINI12864_SET_PLANES MINI12864_FRAMES
#else
#define MINI12864_SET_PLANES 1
#endif

typedef struct {
    uint8_t *planes;        // MINI12864_SET_PLANES frames, MINI12864_PLANE_BYTES each
    bool grey;              // false: only the first frame, shown still
} mini12864_set_t;

// The task that draws: its buffer, and the picture as presented (for snaps, and to know a picture presented again)
static uint8_t *mini12864_draw;
#if MINI12864_DOUBLE_BUFFER
static uint8_t *mini12864_shown_pixels;
#endif
static unsigned mini12864_shown_flags;
static uint16_t mini12864_shown_gamma;
static bool mini12864_shown_valid;
static mini12864_shown_t mini12864_shown;
static bool mini12864_negative;

#if MINI12864_GREY
static uint8_t *mini12864_levels;
static uint16_t mini12864_lut[256];
static bool mini12864_lut_valid;
static uint16_t mini12864_lut_gamma;
static bool mini12864_lut_negative;
static bool mini12864_lut_exact;
#endif

// The sets of frames: the one the refresh sends (-1 before the first), and the one waiting for it (-1 none)
static mini12864_set_t mini12864_sets[2];
static volatile int mini12864_active = -1;
static volatile int mini12864_pending = -1;

// The refresh's own: what the panel holds, the frame due, the panel's state, the bytes it sends
static uint8_t mini12864_panel[MINI12864_PLANE_BYTES];
static bool mini12864_panel_valid;
static uint8_t mini12864_frame;
static uint8_t mini12864_addresses[MINI12864_PAGES][3];
static uint8_t mini12864_commands[8];

// Asked of the refresh, under the lock
static mini12864_settings_t mini12864_settings;
static bool mini12864_contrast_due;
static bool mini12864_flipped_now;
static bool mini12864_flip_due;

static mini12864_stats_t mini12864_stats_now;


#if MINI12864_GREY
static void mini12864_convert(const uint8_t *pixels, unsigned flags, uint16_t gamma, mini12864_set_t *set) {
    bool exact = (flags & MINI12864_EXACT) != 0;
    if (!mini12864_lut_valid || gamma != mini12864_lut_gamma || mini12864_negative != mini12864_lut_negative ||
        exact != mini12864_lut_exact) {
        tone_build(mini12864_lut, gamma, mini12864_negative, exact);
        mini12864_lut_gamma = gamma;
        mini12864_lut_negative = mini12864_negative;
        mini12864_lut_exact = exact;
        mini12864_lut_valid = true;
    }
    bool still = (flags & MINI12864_STILL) != 0;
    set->grey = still ? tone_diffuse(pixels, mini12864_lut, mini12864_levels)
                      : tone_bayer(pixels, mini12864_lut, mini12864_levels);
    planes_build(mini12864_levels, set->planes, set->grey);
}
#else
static void mini12864_convert(const uint8_t *pixels, unsigned flags, uint16_t gamma, mini12864_set_t *set) {
    (void) flags;
    (void) gamma;
    planes_threshold(pixels, mini12864_negative, set->planes);
    set->grey = false;
}
#endif


bool mini12864_init(const mini12864_settings_t *settings, bool flipped) {
    mini12864_draw = mini12864_port_alloc(MINI12864_PIXELS, false);
#if MINI12864_DOUBLE_BUFFER
    mini12864_shown_pixels = mini12864_port_alloc(MINI12864_PIXELS, false);
    if (mini12864_shown_pixels == NULL) {
        return false;
    }
#endif
#if MINI12864_GREY
    mini12864_levels = mini12864_port_alloc(MINI12864_PIXELS, false);
    if (mini12864_levels == NULL) {
        return false;
    }
#endif
    for (int idx = 0; idx < 2; idx += 1) {
        mini12864_sets[idx].planes = mini12864_port_alloc(MINI12864_SET_PLANES * MINI12864_PLANE_BYTES, true);
        if (mini12864_sets[idx].planes == NULL) {
            return false;
        }
    }
    if (mini12864_draw == NULL) {
        return false;
    }
    if (settings != NULL) {
        mini12864_settings = *settings;
    }
    else {
        mini12864_settings.contrast = MINI12864_DEFAULT_CONTRAST;
        mini12864_settings.gamma_x100 = MINI12864_DEFAULT_GAMMA;
    }
    mini12864_flipped_now = flipped;
#if MINI12864_GREY
    planes_init();
#endif

    // Set up with the display off, the panel's memory filled with the glass, then on: nothing shows before it
    static uint8_t setup[24];
    mini12864_port_reset();
    mini12864_chunk_t chunk = {.bytes = setup, .len = (uint16_t) uc1701_setup(setup, flipped), .data = false};
    mini12864_port_send(&chunk, 1);

    memset(mini12864_draw, MINI12864_GLASS, MINI12864_PIXELS);
    mini12864_set_t *first = &mini12864_sets[0];
    memset(first->planes, 0xff, MINI12864_PLANE_BYTES);
    first->grey = false;
    mini12864_chunk_t chunks[MINI12864_PAGES * 2];
    for (int page = 0; page < MINI12864_PAGES; page += 1) {
        uc1701_page_address(mini12864_addresses[page], page, flipped);
        chunks[page * 2] = (mini12864_chunk_t) {.bytes = mini12864_addresses[page], .len = 3, .data = false};
        chunks[page * 2 + 1] = (mini12864_chunk_t) {
            .bytes = first->planes + page * MINI12864_WIDTH, .len = MINI12864_WIDTH, .data = true};
    }
    mini12864_port_send(chunks, MINI12864_PAGES * 2);
    memset(mini12864_panel, 0xff, sizeof(mini12864_panel));
    mini12864_panel_valid = true;
    mini12864_active = 0;

    chunk.len = (uint16_t) uc1701_display_on(setup, mini12864_settings.contrast);
    mini12864_port_send(&chunk, 1);
    return mini12864_port_start();
}


uint8_t *mini12864_framebuffer(void) {
    return mini12864_draw;
}


void mini12864_present(unsigned flags) {
    mini12864_port_lock();
    while (mini12864_pending >= 0) {
        mini12864_port_unlock();
        mini12864_port_wait();
        mini12864_port_lock();
    }
    uint16_t gamma = mini12864_settings.gamma_x100;
    int target = mini12864_active == 0 ? 1 : 0;
    mini12864_port_unlock();

    // The same picture, shown the same way: nothing to do
#if MINI12864_DOUBLE_BUFFER
    if (mini12864_shown_valid && flags == mini12864_shown_flags && gamma == mini12864_shown_gamma &&
        mini12864_negative == mini12864_shown.negative &&
        memcmp(mini12864_draw, mini12864_shown_pixels, MINI12864_PIXELS) == 0) {
        return;
    }
#endif

    uint32_t start = mini12864_port_us();
    mini12864_set_t *set = &mini12864_sets[target];
    mini12864_convert(mini12864_draw, flags, gamma, set);
    uint32_t took = mini12864_port_us() - start;

    mini12864_port_lock();
#if MINI12864_DOUBLE_BUFFER
    memcpy(mini12864_shown_pixels, mini12864_draw, MINI12864_PIXELS);
#endif
    mini12864_shown_valid = true;
    mini12864_shown_flags = flags;
    mini12864_shown_gamma = gamma;
    mini12864_shown.negative = mini12864_negative;
    mini12864_shown.grey = set->grey;
    mini12864_pending = target;
    mini12864_stats_now.presents += 1;
    mini12864_stats_now.present_us = took;
    mini12864_stats_now.present_us_sum += took;
    if (took > mini12864_stats_now.present_us_max) {
        mini12864_stats_now.present_us_max = took;
    }
    mini12864_port_unlock();
}


void mini12864_set_negative(bool negative) {
    mini12864_negative = negative;
}


void mini12864_set_flipped(bool flipped) {
    mini12864_port_lock();
    if (flipped != mini12864_flipped_now) {
        mini12864_flipped_now = flipped;
        mini12864_flip_due = true;
    }
    mini12864_port_unlock();
}


bool mini12864_flipped(void) {
    return mini12864_flipped_now;
}


void mini12864_set_settings(const mini12864_settings_t *settings) {
    mini12864_port_lock();
    if (settings->contrast != mini12864_settings.contrast) {
        mini12864_contrast_due = true;
    }
    mini12864_settings.contrast = settings->contrast > MINI12864_CONTRAST_MAX ? MINI12864_CONTRAST_MAX
                                                                              : settings->contrast;
    uint16_t gamma = settings->gamma_x100;
    mini12864_settings.gamma_x100 = gamma < MINI12864_GAMMA_MIN ? MINI12864_GAMMA_MIN
                                                                : (gamma > MINI12864_GAMMA_MAX ? MINI12864_GAMMA_MAX : gamma);
    mini12864_port_unlock();
}


void mini12864_get_settings(mini12864_settings_t *settings) {
    mini12864_port_lock();
    *settings = mini12864_settings;
    mini12864_port_unlock();
}


void mini12864_copy(uint8_t *out, mini12864_shown_t *shown) {
    mini12864_port_lock();
#if MINI12864_DOUBLE_BUFFER
    memcpy(out, mini12864_shown_pixels, MINI12864_PIXELS);
#else
    memcpy(out, mini12864_draw, MINI12864_PIXELS);
#endif
    if (shown != NULL) {
        *shown = mini12864_shown;
    }
    mini12864_port_unlock();
}


void mini12864_stats(mini12864_stats_t *stats) {
    mini12864_port_lock();
    *stats = mini12864_stats_now;
    mini12864_port_unlock();
}


void mini12864_refresh(void) {
    uint32_t start = mini12864_port_us();
    bool taken = false;
    size_t commands = 0;
    mini12864_port_lock();
    if (mini12864_pending >= 0) {
        mini12864_active = mini12864_pending;
        mini12864_pending = -1;
        taken = true;
    }
    if (mini12864_flip_due) {
        mini12864_flip_due = false;
        commands += uc1701_way_up(mini12864_commands + commands, mini12864_flipped_now);
        for (int page = 0; page < MINI12864_PAGES; page += 1) {
            uc1701_page_address(mini12864_addresses[page], page, mini12864_flipped_now);
        }
        // The panel's memory was written for the other way up
        mini12864_panel_valid = false;
    }
    if (mini12864_contrast_due) {
        mini12864_contrast_due = false;
        commands += uc1701_contrast(mini12864_commands + commands, mini12864_settings.contrast);
    }
    int active = mini12864_active;
    mini12864_port_unlock();
    if (taken) {
        mini12864_port_wake();
    }
    if (active < 0) {
        return;
    }

    mini12864_chunk_t chunks[1 + MINI12864_PAGES * 2];
    size_t count = 0;
    if (commands > 0) {
        chunks[count++] = (mini12864_chunk_t) {.bytes = mini12864_commands, .len = (uint16_t) commands, .data = false};
    }
    const mini12864_set_t *set = &mini12864_sets[active];
    const uint8_t *plane = set->planes;
#if MINI12864_GREY
    if (set->grey) {
        plane += (size_t) mini12864_frame * MINI12864_PLANE_BYTES;
        mini12864_frame = (uint8_t) ((mini12864_frame + 1) % MINI12864_FRAMES);
    }
#endif
    uint8_t sent = 0;
    for (int page = 0; page < MINI12864_PAGES; page += 1) {
        const uint8_t *columns = plane + page * MINI12864_WIDTH;
        if (mini12864_panel_valid && memcmp(columns, mini12864_panel + page * MINI12864_WIDTH, MINI12864_WIDTH) == 0) {
            continue;
        }
        chunks[count++] = (mini12864_chunk_t) {.bytes = mini12864_addresses[page], .len = 3, .data = false};
        chunks[count++] = (mini12864_chunk_t) {.bytes = columns, .len = MINI12864_WIDTH, .data = true};
        sent |= (uint8_t) (1u << page);
    }
    if (count == 0) {
        return;
    }
    uint32_t before = mini12864_port_us();
    mini12864_port_send(chunks, count);
    uint32_t after = mini12864_port_us();
    int pages = 0;
    for (int page = 0; page < MINI12864_PAGES; page += 1) {
        if (sent & (1u << page)) {
            memcpy(mini12864_panel + page * MINI12864_WIDTH, plane + page * MINI12864_WIDTH, MINI12864_WIDTH);
            pages += 1;
        }
    }
    mini12864_panel_valid = true;
    uint32_t own = (before - start) + (mini12864_port_us() - after);

    mini12864_port_lock();
    if (pages > 0) {
        mini12864_stats_now.refreshes += 1;
        mini12864_stats_now.pages += (uint32_t) pages;
        mini12864_stats_now.refresh_us = own;
        if (own > mini12864_stats_now.refresh_us_max) {
            mini12864_stats_now.refresh_us_max = own;
        }
        mini12864_stats_now.send_us = after - before;
        mini12864_stats_now.refresh_us_sum += own;
        mini12864_stats_now.send_us_sum += after - before;
    }
    mini12864_stats_now.grey = set->grey;
    mini12864_port_unlock();
}
