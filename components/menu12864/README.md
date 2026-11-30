# menu12864: OpenTrickler's menu system for the mini 12864

A menu for a 128 x 64 screen and a knob with a click and a Back button: OpenTrickler's navigator and its LVGL view
(the OpenTrickler controller's `src/ui/menu/menu_nav.c` and `src/ui/view_12864/menu_view_12864.c`, its ADR-010),
with OpenTrickler's own pages, jobs, number editor and settings left in OpenTrickler. Ported for the Open Messenger
(its ADR-003, gate 2) and kept free of it, so OpenTrickler can take it back. GPLv3, as both.

## What it does

- **The navigator (`menu_nav.h`) knows no pixels.** An app gives its pages as tables of rows; the navigator keeps the
  stack of what is open, each page's focus and scroll, and takes the four keys (the knob's two turns, its click,
  Back). It fills a screen model (`menu_screen_t`) that says what is on screen, in words.
- **The view (`menu_view.h`) draws the model with LVGL** in OpenTrickler's grid and faces: a bold title with "< "
  when it is Back, a rule, then the page. A model equal to the last one drawn costs a compare.
- **Rows:** a page to open, an action, a choice (its options on a page of their own, the current one checked), and
  lines only to read. A row's value is read when drawn, from a function of the app's.
- **Pages:** a list; notes (lines of a key and a value, scrolled, that may end in a button reached by scrolling to
  it); a dialog (its message, Cancel and its action as softkeys, opening on Cancel); a code (a QR code a phone scans,
  lines beside it).
- Turned up past a page's first row, its title is focused, and a click on it goes back, as Back does.

## Using it

```c
static void network(char *out, size_t room) { snprintf(out, room, "%s", my_network); }
static const menu_row_t main_rows[] = {
    {.label = "Wi-Fi", .kind = MENU_ROW_PAGE, .page = &wifi_page, .value = network},
    {.label = "About", .kind = MENU_ROW_PAGE, .page = &about_page},
};
static const menu_page_t main_page = {
    .kind = MENU_PAGE_LIST, .id = "menu", .title = "Menu", .rows = main_rows, .row_count = 2,
};

menu_view_init(lv_screen_active(), &my_regular_font, &my_bold_font);
menu_nav_set_shown(menu_view_list_rows(), menu_view_notes_lines());
menu_nav_open(&main_page);
// on each key:
if (!menu_nav_key(MENU_KEY_NEXT)) { /* the menu closed */ }
menu_screen_t screen;
menu_nav_screen(&screen);
screen.mark = joined;           // the title's mark at the right
menu_view_draw(&screen);
// then have LVGL draw and the panel show it
```

The faces are any LVGL fonts; the grid's heights follow from the regular face's cap and descent (OpenTrickler's
helvR08 and helvB08: rows of 13 px, notes' lines of 11). The view uses LVGL's copy of Nayuki's QR encoder
(`LV_USE_QRCODE`).

## Importing it

Copy this folder. Under ESP-IDF put it in `components/` (LVGL 9.6 comes from `idf_component.yml`); in OpenTrickler
its `CMakeLists.txt` calls `ot_module()`; elsewhere it is a static library `menu12864` needing a target `lvgl`.

## What is not OpenTrickler's

The Open Messenger's mock-ups, which its screens are compared with pixel for pixel, set three things OpenTrickler's
view does otherwise: a value too wide for its line is cut with an ellipsis (OpenTrickler wraps it onto a second
line, or cuts it with none); the code page draws its modules a pixel each from (4, 17) under a title, its lines at x 42
(OpenTrickler's is a 64 x 64 square of 2 px modules with no title); a click on notes before their end does nothing
(OpenTrickler's turns the page). OpenTrickler's own kinds of screen (the number editor, a job,
the cleanup's control) are not here.
