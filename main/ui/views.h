#ifndef VIEWS_H_
#define VIEWS_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "esp_err.h"

#include "text.h"

/*
 * The pager's screens, drawn as tools/ui_mock/pager_12864.py draws them (ADR-001): the same grid, fonts, wrapping
 * and rounding, so a snap of the unit equals the mock of the same state pixel for pixel.
 */

// Rows of the list and lines of a message on a screen (Faces.lines)
extern int views_lines;

// The list's focus on its title (which opens Settings), not on a message
#define VIEWS_TITLE SIZE_MAX

// What a row of the list shows
typedef struct {
    const uint32_t *from;
    size_t from_n;
    const uint32_t *text;       // newlines shown as spaces
    size_t text_n;
    bool unread;
} views_row_t;

/**
 * The grid's numbers from the fonts (Faces). After font_init().
 */
esp_err_t views_init(void);

/**
 * A message on the whole screen: its sender and time in the band, its lines from `first`, a scroll bar when they
 * run on.
 *
 * @param rule_px the rule's length under the band: the time left (DISPLAY_WIDTH when opened from the list).
 */
void views_read(const uint32_t *from, size_t from_n, const char *time, const uint32_t *text,
                const text_line_t *lines, size_t line_count, size_t first, int rule_px, bool joined);

/**
 * The list: the rows from `first`, the focused one in reverse (VIEWS_TITLE: the title), a mark before each unread
 * one.
 *
 * @param rows the messages' rows shown, the first of them row `first` of the list.
 * @param count the messages kept.
 */
void views_list(const views_row_t *rows, size_t shown, size_t first, size_t focus, size_t count, size_t unread,
                bool joined);

/**
 * The list with nothing in it: where agents post (or that the unit is not on Wi-Fi), its title focused.
 */
void views_empty(const char *host, bool joined);

/**
 * Settings: the network, the unit's name and address ("" for none), and Set up Wi-Fi again, focused.
 */
void views_settings(const char *network, const char *host, const char *address, bool joined);

/**
 * Set up again, asked first: Cancel and Set up, one of them focused.
 */
void views_confirm(const char *network, bool joined, bool focus_setup);

/**
 * The set-up with the ESP SoftAP Prov app: the app's QR code (the trial), the unit's network, the app, the PoP.
 *
 * @return true when the QR code was drawn; false, the text alone.
 */
bool views_setup(const char *setup_name, const char *pop, bool failed);

/**
 * A step of the hello: Claude-chan at her height and pose, the bubble with the sender's name when `words`.
 * views_hello_bubble() makes the bubble for a name first.
 */
void views_hello(int top, int pose, bool words);

/**
 * The bubble for a name, worked out once a hello (its shape costs a few thousand power functions).
 */
void views_hello_bubble(const uint32_t *from, size_t from_n);

/**
 * The words in the hello's bubble under the name.
 */
#define VIEWS_HELLO_WORDS "has a message!"

#endif  // VIEWS_H_
