#ifndef MENU_H_
#define MENU_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/*
 * The menu's pages (ADR-002), drawn as tools/ui_mock/menu_12864.py draws them: OpenTrickler's faces (helvR08,
 * helvB08) and grid, so a snap of the unit equals the mock of the same state pixel for pixel. Opened from the list's
 * title: Wi-Fi (its card, Set up again and the set-up), Idle after (a choice), Display (the panel's calibration,
 * ADR-003), About.
 */

// A page's focus on its "<" title, which goes back on a click
#define MENU_TITLE (-1)

// The menu's rows
typedef enum {
    MENU_ROW_WIFI = 0,
    MENU_ROW_IDLE,
    MENU_ROW_DISPLAY,       // the driver's calibration page (ADR-003)
    MENU_ROW_ABOUT,
    MENU_ROWS,
} menu_row_t;

// The Wi-Fi card's focus: its title, its top (nothing a click does), its button (Set up again)
typedef enum {
    MENU_CARD_TITLE = 0,
    MENU_CARD_TOP,
    MENU_CARD_BUTTON,
} menu_card_focus_t;

// Rows a page shows, and the "Idle after" choices
#define MENU_LIST_ROWS 4
#define MENU_IDLE_CHOICES 6

/**
 * The grid's numbers from the menu's faces. After font_init().
 */
esp_err_t menu_init(void);

/**
 * OpenTrickler's Wi-Fi mark (full bars), 11 x 8, its top left at (x, y): the titles' and the idle clock's.
 */
void menu_icon_bars(int x, int y);

/**
 * "Idle after"'s choice at an index, in seconds (0: never).
 */
uint32_t menu_idle_seconds(int index);

/**
 * The index of a choice in seconds, or -1 when it is not one.
 */
int menu_idle_index(uint32_t seconds);

/**
 * The menu: Wi-Fi with the network's name, Idle after with its choice, Display, About.
 *
 * @param focus a menu_row_t, or MENU_TITLE.
 * @param network the stored network's name, "" for none.
 */
void menu_draw_menu(int focus, const char *network, uint32_t idle_after_s, bool joined);

/**
 * "Idle after"'s page: its choices from `first`, the stored one checked.
 *
 * @param focus the focused choice, or MENU_TITLE.
 */
void menu_draw_idle(uint32_t now_s, int focus, int first, bool joined);

/**
 * The Wi-Fi card: joined, the network, the address, the unit's name and the signal; not joined, why, the network and
 * the name; Set up again at its end.
 *
 * @param state the Wi-Fi service's state name (wifi_state_name()).
 */
void menu_draw_wifi(const char *state, const char *network, const char *address, const char *host, int signal,
                    menu_card_focus_t focus, bool joined);

/**
 * Set up again, asked first: Cancel and Set up, one of them focused.
 */
void menu_draw_confirm(const char *network, bool focus_setup, bool joined);

/**
 * About: the firmware's version, the unit's id, the messages kept, how long it has been up.
 *
 * @param up as uptime_words() makes it.
 * @param focus MENU_CARD_TITLE or MENU_CARD_TOP.
 */
void menu_draw_about(const char *version, const char *unit, size_t kept, size_t slots, const char *up,
                     menu_card_focus_t focus, bool joined);

/**
 * How long the unit has been up, in About's words: "3 d 4 h", "2 h 5 min", "7 min".
 */
void menu_uptime_words(int64_t seconds, char *out, size_t size);

/**
 * The set-up with the ESP SoftAP Prov app: the app's QR code, the unit's network, the app, the PoP.
 *
 * @return true when the QR code was drawn; false, the steps alone.
 */
bool menu_draw_setup(const char *setup_name, const char *pop, bool failed);

#endif  // MENU_H_
