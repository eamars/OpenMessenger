#ifndef MENU_NAV_H_
#define MENU_NAV_H_

/*
 * A menu's navigator, OpenTrickler's (its src/ui/menu/menu_nav.c, ADR-010) with its own pages left out: the pages as
 * tables an app gives, the stack of what is open with each one's focus, and the four keys. It knows no pixels and no
 * toolkit: it fills a screen model (menu_screen_t) that a view draws (menu_view.h, the mini 12864's with LVGL). One
 * task calls it.
 *
 * The kinds of page, as OpenTrickler's skill embedded-ui-design sets them:
 *   list     a title and rows of label and value, one focused; a choice's own page is one, its option checked
 *   dialog   a message of its info rows, Cancel and its action as two softkeys, opening on Cancel
 *   notes    lines of a key and a value, no focus, scrolled by the knob, that may end in a button reached only by
 *            scrolling to it (a card when there is none)
 *   code     a QR code and lines beside it (a set-up a phone scans)
 * A title is Back when the page has one under it: turned up past the first row the title is focused, and a click on it
 * goes back, as Back does.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MENU_KEY_NEXT = 0,  // the knob a detent clockwise
    MENU_KEY_PREV,      // anticlockwise
    MENU_KEY_ENTER,     // a click
    MENU_KEY_BACK,      // the Back button
} menu_key_t;

typedef enum {
    MENU_ROW_PAGE = 0,  // opens a page
    MENU_ROW_ACTION,    // does something (act)
    MENU_ROW_CHOICE,    // one of a list, chosen on its own page, the current one checked
    MENU_ROW_INFO,      // read only: a notes' line, a dialog's message
} menu_row_kind_t;

typedef enum {
    MENU_PAGE_LIST = 0,
    MENU_PAGE_DIALOG,
    MENU_PAGE_NOTES,
    MENU_PAGE_CODE,
} menu_page_kind_t;

#define MENU_TEXT 48
#define MENU_ROWS_MAX 12
#define MENU_CODE_TEXT 128

typedef struct menu_row menu_row_t;
typedef struct menu_page menu_page_t;

struct menu_row {
    const char *label;
    menu_row_kind_t kind;
    const menu_page_t *page;                    // MENU_ROW_PAGE
    void (*value)(char *out, size_t room);      // the value at the right (a list's, a notes' line's); NULL: none
    void (*act)(void);                          // MENU_ROW_ACTION
    bool opens;                                 // an action that opens something of the app's own: ">" after it
    // MENU_ROW_CHOICE: its options, the current one, and choosing one
    int (*count)(void);
    const char *(*option)(int idx);
    int (*current)(void);
    void (*choose)(int idx);
    bool (*shown)(void);                        // NULL: always
    bool bold;                                  // its value in the bold face (a code page's names)
};

struct menu_page {
    menu_page_kind_t kind;
    const char *id;
    const char *title;
    void (*title_now)(char *out, size_t room);  // a title that changes; NULL: title
    const menu_row_t *rows;
    uint8_t row_count;
    void (*code)(char *out, size_t room);       // MENU_PAGE_CODE: the code's text
};

typedef enum {
    MENU_SCREEN_LIST = 0,
    MENU_SCREEN_DIALOG,
    MENU_SCREEN_NOTES,
    MENU_SCREEN_CODE,
} menu_screen_kind_t;

// What is on screen, in words: what a view draws
typedef struct {
    menu_screen_kind_t kind;
    const char *id;                         // the page's id, or the choice's row's label
    char title[MENU_TEXT];
    bool title_back;                        // "< " before it: a click on it, or Back, goes up
    bool choice;                            // a choice's own page: its option checked, no ">"
    int8_t focus;                           // a list's focused row, -1 the title; notes: -1 the title, else 0
    uint8_t first;                          // the first row or line shown
    uint8_t row_count;
    char row_label[MENU_ROWS_MAX][MENU_TEXT];
    char row_value[MENU_ROWS_MAX][MENU_TEXT];
    bool row_opens[MENU_ROWS_MAX];
    bool row_chosen[MENU_ROWS_MAX];
    bool row_bold[MENU_ROWS_MAX];
    char button[MENU_TEXT];                 // notes' button, "" for none
    bool button_reached;                    // scrolled to: shown in reverse, a click presses it
    char softkey_left[MENU_TEXT];
    char softkey_right[MENU_TEXT];
    int8_t softkey_focus;                   // 0 the left, 1 the right
    char code[MENU_CODE_TEXT];
    bool mark;                              // the title's mark at the right (the app sets it: the network joined)
} menu_screen_t;

/**
 * Open the menu at its root page, nothing under it. The first row that does something is focused.
 */
void menu_nav_open(const menu_page_t *root);

/**
 * Whether the root page's title is Back too (the app's own screen is under the menu): "< " before it, and a click on
 * it closes the menu as Back does.
 */
void menu_nav_set_root_back(bool back);

/**
 * A key. An action's act() and a choice's choose() are called from here.
 *
 * @return false when the key closed the menu (Back, or the title's click, on its root page).
 */
bool menu_nav_key(menu_key_t key);

/**
 * Close the page on top, as Back does; an action's act() may call it.
 */
void menu_nav_back(void);

/**
 * Open a page over the one on top; an action's act() may call it.
 */
void menu_nav_push(const menu_page_t *page);

// Whether the menu is open, and how many pages deep
bool menu_nav_is_open(void);
int menu_nav_depth(void);

/**
 * The screen as it is now, the values read now.
 */
void menu_nav_screen(menu_screen_t *screen);

/**
 * The rows a list shows at once and the lines notes show, so the navigator scrolls as the view draws.
 */
void menu_nav_set_shown(uint8_t list_rows, uint8_t notes_lines);

#ifdef __cplusplus
}
#endif

#endif  // MENU_NAV_H_
