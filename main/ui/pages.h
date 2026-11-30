#ifndef PAGES_H_
#define PAGES_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "knob.h"

/*
 * The pager's menu (ADR-002), its pages on OpenTrickler's menu system (components/menu12864, ADR-003): opened from the
 * list's title, Wi-Fi (its card, Set up again asked first), Idle after (a choice, stored), Display (the driver's
 * calibration page), About; and the set-up's code, shown by itself whenever the unit waits for the app. Drawn as
 * tools/ui_mock/menu_12864.py draws them, so a snap equals the mock of the same state pixel for pixel. Only the UI
 * task calls these.
 */

// "Idle after"'s choices
#define PAGES_IDLE_CHOICES 6

// What the pages ask of the UI
typedef struct {
    uint32_t (*idle_after)(void);           // "Idle after" now, in seconds (0 never)
    void (*choose_idle_after)(uint32_t seconds);
    void (*open_display)(void);             // Display: the calibration page, the menu under it
    void (*open_setup)(void);               // Wi-Fi while the unit waits for the app: the set-up's page
} pages_ui_t;

/**
 * The view on LVGL's screen and the pages' grid. After frame_init().
 */
esp_err_t pages_init(const pages_ui_t *ui);

// The menu opened at its first row, Wi-Fi
void pages_open_menu(void);

// The set-up's code page by itself; a click or Back closes it
void pages_open_setup(void);

/**
 * A press on the page shown.
 *
 * @return false when it closed the menu or the set-up's page.
 */
bool pages_key(knob_event_t event);

bool pages_is_open(void);

// Whether the page shown is the set-up's code
bool pages_in_setup(void);

/**
 * The page shown drawn, with what it shows in words for a snap ("menu focus=0 idle=60 joined=1" and the like).
 */
void pages_draw(void);

/**
 * "Idle after"'s choice at an index, in seconds (0: never), and the index of a choice in seconds (-1: not one).
 */
uint32_t pages_idle_seconds(int index);
int pages_idle_index(uint32_t seconds);

/**
 * How long the unit has been up, in About's words: "3 d 4 h", "2 h 5 min", "7 min".
 */
void pages_uptime_words(int64_t seconds, char *out, size_t size);

/**
 * OpenTrickler's Wi-Fi mark (full bars), 11 x 8, its top left at (x, y), on the frame: the idle clock's.
 */
void pages_icon_bars(int x, int y);

#endif  // PAGES_H_
