/*
    Doom's menus and questions as text (ADR-004), a port of tools/ui_mock/doom_12864.py's menu() and question():
    change both together, or rc_run.py doom's comparison fails. The grid is the pager's menu's (menu_12864.py), in the
    glass on black as the HUD is.
*/
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "doom_font.h"
#include "doom_menu.h"

#include "doom_engine.h"
#include "i_system.h"

#define W 128
#define H 64
#define BLACK 0
#define GLASS 255
#define UNAVAILABLE 128

#define TITLE_BASE 9
#define RULE_Y 11
#define CONTENT_TOP 13
#define ROW_H 13
#define MENU_ROWS 4
#define QUESTION_LINES 5
#define QUESTION_LINES_MAX 32

// The menu given for the frame being drawn: PrBoom's M_Drawer fills it before the frame is presented
static doom_menu_t doom_menu_next;


void I_MenuTitle(const char *title) {
    doom_menu_next.kind = DOOM_MENU_LIST;
    snprintf(doom_menu_next.title, sizeof(doom_menu_next.title), "%s", title);
    doom_menu_next.count = 0;
    doom_menu_next.focus = 0;
}


void I_MenuRow(const char *label, const char *value, boolean available, boolean focused) {
    if (doom_menu_next.kind != DOOM_MENU_LIST || doom_menu_next.count >= DOOM_MENU_ROWS_MAX) {
        return;
    }
    doom_menu_row_t *row = &doom_menu_next.rows[doom_menu_next.count];
    snprintf(row->label, sizeof(row->label), "%s", label);
    snprintf(row->value, sizeof(row->value), "%s", value);
    row->available = available;
    if (focused) {
        doom_menu_next.focus = doom_menu_next.count;
    }
    doom_menu_next.count++;
}


void I_MenuQuestion(const char *text) {
    doom_menu_next.kind = DOOM_MENU_QUESTION;
    snprintf(doom_menu_next.question, sizeof(doom_menu_next.question), "%s", text);
}


static void doom_menu_rect(uint8_t *fb, int x, int y, int w, int h, uint8_t grey) {
    for (int yy = y < 0 ? 0 : y; yy < y + h && yy < H; yy++) {
        for (int xx = x < 0 ? 0 : x; xx < x + w && xx < W; xx++) {
            fb[yy * W + xx] = grey;
        }
    }
}


static void doom_menu_list(uint8_t *fb, const doom_menu_t *menu) {
    const doom_font_t *text = &doom_font_text;
    int row_base = (ROW_H - 1 - (text->cap + text->descent)) / 2 + text->cap;
    doom_menu_rect(fb, 0, 0, W, H, BLACK);
    doom_font_draw(fb, &doom_font_digits, 1, TITLE_BASE, menu->title, (int) strlen(menu->title), GLASS);
    doom_menu_rect(fb, 0, RULE_Y, W, 1, GLASS);
    int count = menu->count;
    int edge = count > MENU_ROWS ? W - 5 : W - 3;
    // The first row shown: the focus second from the top where the page lets it
    int first = menu->focus - 1 < count - MENU_ROWS ? menu->focus - 1 : count - MENU_ROWS;
    first = first < 0 ? 0 : first;
    for (int idx = first; idx < count && idx < first + MENU_ROWS; idx++) {
        const doom_menu_row_t *row = &menu->rows[idx];
        int top = CONTENT_TOP + (idx - first) * ROW_H;
        int base = top + row_base;
        uint8_t ink = row->available ? GLASS : UNAVAILABLE;
        if (idx == menu->focus) {
            doom_menu_rect(fb, 0, top, edge + 2, ROW_H - 1, GLASS);
            ink = BLACK;
        }
        int right = edge;
        int value_len = (int) strlen(row->value);
        if (value_len > 0) {
            int value_w = doom_font_width(text, row->value, value_len);
            doom_font_draw(fb, text, right - value_w, base, row->value, value_len, ink);
            right -= value_w + 6;
        }
        doom_font_line_t label = {.at = row->label, .len = (int) strlen(row->label)};
        if (doom_font_width(text, label.at, label.len) > right - 3) {
            doom_font_cut(text, &label, right - 3);
        }
        doom_font_draw_line(fb, text, 3, base, &label, ink);
    }
    if (count > MENU_ROWS) {
        int span = H - CONTENT_TOP;
        int length = span * MENU_ROWS / count;
        length = length < 4 ? 4 : length;
        int at = CONTENT_TOP + (span - length) * first / (count - MENU_ROWS);
        doom_menu_rect(fb, W - 1, CONTENT_TOP, 1, span, GLASS);
        doom_menu_rect(fb, W - 3, at, 3, length, GLASS);
    }
}


// Doom broke its lines for 320 pixels: a line break is a space here, a blank line ("\n\n") starts a new paragraph.
// Each paragraph goes into `words` with its spaces made single, ended by '\0'. Returns the paragraphs.
static int doom_menu_paragraphs(const char *text, char *words, size_t size, const char **starts, int room) {
    int count = 0;
    size_t len = 0;
    bool open = false;      // a paragraph has words
    bool space = false;     // a space is due before the next word
    for (const char *c = text; ; c++) {
        bool end = *c == '\0' || (c[0] == '\n' && c[1] == '\n');
        if (end) {
            if (open && len < size) {
                words[len++] = '\0';
            }
            open = false;
            space = false;
            if (*c == '\0') {
                break;
            }
            c++;
            continue;
        }
        if (isspace((unsigned char) *c)) {
            space = open;
            continue;
        }
        if (!open) {
            if (count >= room || len + 2 >= size) {
                break;
            }
            starts[count++] = words + len;
            open = true;
        }
        else if (space && len + 2 < size) {
            words[len++] = ' ';
        }
        space = false;
        if (len + 1 < size) {
            words[len++] = *c;
        }
    }
    if (open) {
        words[len < size ? len : size - 1] = '\0';
    }
    return count;
}


static void doom_menu_question(uint8_t *fb, const doom_menu_t *menu) {
    const doom_font_t *text = &doom_font_text;
    char words[DOOM_MENU_QUESTION_MAX + 1];
    const char *paragraphs[QUESTION_LINES_MAX];
    doom_font_line_t lines[QUESTION_LINES_MAX];
    doom_menu_rect(fb, 0, 0, W, H, BLACK);
    int count = 0;
    int found = doom_menu_paragraphs(menu->question, words, sizeof(words), paragraphs, QUESTION_LINES_MAX);
    for (int p = 0; p < found && count < QUESTION_LINES_MAX; p++) {
        count += doom_font_wrap(text, paragraphs[p], W - 4, lines + count, QUESTION_LINES_MAX - count);
    }
    if (count > QUESTION_LINES) {
        doom_font_cut(text, &lines[QUESTION_LINES - 1], W - 4);
        count = QUESTION_LINES;
    }
    int line_h = text->cap + text->descent + 1;
    int top = (H - (line_h * count - 1)) / 2;
    for (int n = 0; n < count; n++) {
        int x = (W - doom_font_line_width(text, &lines[n])) / 2;
        doom_font_draw_line(fb, text, x, top + n * line_h + text->cap, &lines[n], GLASS);
    }
}


bool doom_menu_draw(uint8_t *fb, doom_menu_t *shown) {
    *shown = doom_menu_next;
    doom_menu_next.kind = DOOM_MENU_NONE;
    if (shown->kind == DOOM_MENU_LIST) {
        doom_menu_list(fb, shown);
    }
    else if (shown->kind == DOOM_MENU_QUESTION) {
        doom_menu_question(fb, shown);
    }
    return shown->kind != DOOM_MENU_NONE;
}
