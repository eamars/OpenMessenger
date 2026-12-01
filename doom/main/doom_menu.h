#ifndef DOOM_MENU_H_
#define DOOM_MENU_H_

#include <stdbool.h>
#include <stdint.h>

/*
 * Doom's menus and questions as text on the mini 12864 (ADR-004), a port of tools/ui_mock/doom_12864.py's menu() and
 * question(): PrBoom's M_Drawer gives the menu's title and rows, or the question, each frame it is up (I_MenuTitle,
 * I_MenuRow, I_MenuQuestion); they are drawn over the whole 128 x 64 after the downscale, in place of the HUD.
 */

#define DOOM_MENU_ROWS_MAX 8
#define DOOM_MENU_LABEL_MAX 32
#define DOOM_MENU_VALUE_MAX 4
#define DOOM_MENU_TITLE_MAX 24
#define DOOM_MENU_QUESTION_MAX 200

typedef enum {
    DOOM_MENU_NONE,
    DOOM_MENU_LIST,         // a menu: a title and rows
    DOOM_MENU_QUESTION,     // a message waiting for a key
} doom_menu_kind_t;

typedef struct {
    char label[DOOM_MENU_LABEL_MAX];
    char value[DOOM_MENU_VALUE_MAX];    // "" for none
    bool available;                     // false: Doom will not take it (an empty slot to load)
} doom_menu_row_t;

// What a frame showed of Doom's menu, for the console's snap (rc_run.py compares it with the mock)
typedef struct {
    doom_menu_kind_t kind;
    char title[DOOM_MENU_TITLE_MAX];
    doom_menu_row_t rows[DOOM_MENU_ROWS_MAX];   // the rows the cursor can land on, in order
    int count;
    int focus;                                  // the focused row's index in rows
    char question[DOOM_MENU_QUESTION_MAX];      // Doom's text as it gave it, its line breaks kept
} doom_menu_t;

/**
 * The menu Doom gave for this frame drawn on a 128 x 64 framebuffer, and forgotten: the next frame's comes with it.
 * Called by the game's task, after the downscale.
 *
 * @param shown what was drawn.
 * @return whether there was one.
 */
bool doom_menu_draw(uint8_t *framebuffer, doom_menu_t *shown);

#endif  // DOOM_MENU_H_
