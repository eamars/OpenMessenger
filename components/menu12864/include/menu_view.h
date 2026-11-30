#ifndef MENU_VIEW_H_
#define MENU_VIEW_H_

/*
 * The mini 12864's view of the navigator's screen (menu_nav.h), with LVGL: OpenTrickler's grid and faces
 * (its src/ui/view_12864/menu_view_12864.c, ADR-010). Black is ink on the bright glass; the app presents what LVGL
 * draws (on this repository's driver, components/mini12864).
 *
 *   0-10    the title in bold, "< " before it when it is Back, in reverse when focused; the mark at the right
 *   11      a rule
 *   13-63   a list: rows of 13 px, label left, value right, ">" for a row that opens something, the chosen
 *           option checked; notes: lines of the text's height and 1, key left and value right, ending in a button
 *   29, 40  a dialog's lines, centred
 *   53-63   the softkeys: Cancel at the left, the action at the right, the focused one in reverse
 *   the code: its modules 1 px from (4, 17), its lines at x 42
 * Every text is placed by its baseline, so the faces' heights decide nothing else.
 */

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#include "menu_nav.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The view's container on `parent` (a screen), hidden until a screen is drawn.
 *
 * @param regular the text's face (OpenTrickler's helvR08).
 * @param bold the titles' (helvB08).
 * @return false when the faces' heights do not fit the grid.
 */
bool menu_view_init(lv_obj_t *parent, const lv_font_t *regular, const lv_font_t *bold);

/**
 * A screen drawn: its objects made again only when it differs from the one drawn last. The container shown.
 */
void menu_view_draw(const menu_screen_t *screen);

// The container hidden, for the app's own screens
void menu_view_hide(void);

// The rows a list shows and the lines notes show (menu_nav_set_shown())
uint8_t menu_view_list_rows(void);
uint8_t menu_view_notes_lines(void);

// Whether the last code page's QR code fitted and was drawn
bool menu_view_code_drawn(void);

// Whether a code's text fits the view's QR code (a code page's lines may say otherwise when it does not)
bool menu_view_code_fits(const char *text);

#ifdef __cplusplus
}
#endif

#endif  // MENU_VIEW_H_
