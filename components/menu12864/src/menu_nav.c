/*
    A menu's navigator, OpenTrickler's (its src/ui/menu/menu_nav.c, ADR-010, gate 4), its own pages, jobs, editor and
    settings left in OpenTrickler: the stack of what is open, each one's focus and scroll, the keys, and the screen
    model. No row draws: menu_nav_screen() says what is on screen, in words.
*/
#include <stdio.h>
#include <string.h>

#include "menu_nav.h"

#define NAV_FRAMES_MAX 8

typedef enum {
    FRAME_PAGE = 0,
    FRAME_CHOICE,       // a choice's own page: its options, the current one checked
} frame_kind_t;

typedef struct {
    frame_kind_t kind;
    const menu_page_t *page;            // FRAME_PAGE
    const menu_row_t *row;              // FRAME_CHOICE: the row it sets
    int8_t focus;                       // a shown row's index; -1 the title, which is Back
    uint8_t first;                      // the first row or line shown
    int8_t softkey;                     // a dialog's focused softkey: 0 Cancel, 1 its action
} frame_t;

static frame_t nav_frames[NAV_FRAMES_MAX];
static int nav_depth;
static bool nav_root_back;
static uint8_t nav_list_rows = 4;
static uint8_t nav_notes_lines = 4;


static frame_t *nav_top(void) {
    return &nav_frames[nav_depth - 1];
}


static frame_t *nav_push_frame(frame_kind_t kind) {
    if (nav_depth == NAV_FRAMES_MAX) {
        nav_depth -= 1;     // the deepest is dropped rather than refuse a page: never seen with a tree's depth
    }
    frame_t *frame = &nav_frames[nav_depth++];
    memset(frame, 0, sizeof(*frame));
    frame->kind = kind;
    return frame;
}


static bool nav_row_shown(const menu_row_t *row) {
    return row->shown == NULL || row->shown();
}


// The page's rows shown now, as pointers; their count
static uint8_t nav_rows(const menu_page_t *page, const menu_row_t **out) {
    uint8_t count = 0;
    for (uint8_t idx = 0; idx < page->row_count && count < MENU_ROWS_MAX; idx += 1) {
        if (nav_row_shown(&page->rows[idx])) {
            out[count++] = &page->rows[idx];
        }
    }
    return count;
}


void menu_nav_push(const menu_page_t *page) {
    frame_t *frame = nav_push_frame(FRAME_PAGE);
    frame->page = page;
    // The first row that does something
    const menu_row_t *rows[MENU_ROWS_MAX];
    uint8_t count = nav_rows(page, rows);
    for (uint8_t idx = 0; idx < count; idx += 1) {
        if (rows[idx]->kind != MENU_ROW_INFO) {
            frame->focus = (int8_t) idx;
            break;
        }
    }
}


static void nav_push_choice(const menu_row_t *row) {
    frame_t *frame = nav_push_frame(FRAME_CHOICE);
    frame->row = row;
    int now = row->current();
    frame->focus = (int8_t) (now >= 0 ? now : 0);
    frame->first = frame->focus < nav_list_rows ? 0 : (uint8_t) (frame->focus - nav_list_rows + 1);
}


void menu_nav_open(const menu_page_t *root) {
    nav_depth = 0;
    menu_nav_push(root);
}


void menu_nav_set_root_back(bool back) {
    nav_root_back = back;
}


void menu_nav_back(void) {
    if (nav_depth > 0) {
        nav_depth -= 1;
    }
}


bool menu_nav_is_open(void) {
    return nav_depth > 0;
}


int menu_nav_depth(void) {
    return nav_depth;
}


void menu_nav_set_shown(uint8_t list_rows, uint8_t notes_lines) {
    nav_list_rows = list_rows;
    nav_notes_lines = notes_lines;
}


// --- Lists

static bool nav_row_acts(const frame_t *frame, int idx) {
    if (frame->kind == FRAME_CHOICE) {
        return true;
    }
    const menu_row_t *rows[MENU_ROWS_MAX];
    uint8_t count = nav_rows(frame->page, rows);
    return idx < count && rows[idx]->kind != MENU_ROW_INFO;
}


static void nav_list_key(frame_t *frame, menu_key_t key, int count) {
    switch (key) {
        case MENU_KEY_NEXT:
            for (int idx = frame->focus + 1; idx < count; idx += 1) {
                if (nav_row_acts(frame, idx)) {
                    frame->focus = (int8_t) idx;
                    break;
                }
            }
            if (frame->focus >= frame->first + nav_list_rows) {
                frame->first = (uint8_t) (frame->focus - nav_list_rows + 1);
            }
            return;
        case MENU_KEY_PREV: {
            int idx = frame->focus - 1;
            while (idx >= 0 && !nav_row_acts(frame, idx)) {
                idx -= 1;
            }
            frame->focus = (int8_t) (idx < 0 ? -1 : idx);      // -1: the title, which is Back; it stops there
            if (frame->focus >= 0 && frame->focus < frame->first) {
                frame->first = (uint8_t) frame->focus;
            }
            return;
        }
        case MENU_KEY_BACK:
            menu_nav_back();
            return;
        case MENU_KEY_ENTER:
            break;
    }
    if (frame->focus < 0) {
        menu_nav_back();        // the title is Back
        return;
    }
    if (frame->kind == FRAME_CHOICE) {
        const menu_row_t *row = frame->row;
        int idx = frame->focus;
        menu_nav_back();
        row->choose(idx);
        return;
    }
    const menu_row_t *rows[MENU_ROWS_MAX];
    uint8_t shown = nav_rows(frame->page, rows);
    if (frame->focus >= shown) {
        return;
    }
    const menu_row_t *row = rows[frame->focus];
    switch (row->kind) {
        case MENU_ROW_PAGE:
            menu_nav_push(row->page);
            break;
        case MENU_ROW_CHOICE:
            nav_push_choice(row);
            break;
        case MENU_ROW_ACTION:
            row->act();
            break;
        case MENU_ROW_INFO:
            break;
    }
}


// --- Dialogs, notes and codes

// Notes' lines: each shown info row a line, and the button, the action row, a line of its own after them
static uint8_t nav_note_lines(const menu_page_t *page, const menu_row_t **button) {
    const menu_row_t *rows[MENU_ROWS_MAX];
    uint8_t shown = nav_rows(page, rows);
    uint8_t lines = 0;
    *button = NULL;
    for (uint8_t idx = 0; idx < shown; idx += 1) {
        if (rows[idx]->kind == MENU_ROW_ACTION) {
            *button = rows[idx];
        }
        else {
            lines += 1;
        }
    }
    return lines;
}


// The first line notes may show: the button, when there is one, is the last line
static uint8_t nav_last_first(const menu_page_t *page) {
    const menu_row_t *button;
    uint8_t total = nav_note_lines(page, &button) + (button != NULL ? 1 : 0);
    return total > nav_notes_lines ? (uint8_t) (total - nav_notes_lines) : 0;
}


static const menu_row_t *nav_action(const menu_page_t *page) {
    for (uint8_t idx = 0; idx < page->row_count; idx += 1) {
        if (page->rows[idx].kind == MENU_ROW_ACTION && nav_row_shown(&page->rows[idx])) {
            return &page->rows[idx];
        }
    }
    return NULL;
}


static void nav_page_kind_key(frame_t *frame, menu_key_t key) {
    const menu_page_t *page = frame->page;
    if (key == MENU_KEY_BACK) {
        menu_nav_back();
        return;
    }
    if (page->kind == MENU_PAGE_CODE) {
        if (key == MENU_KEY_ENTER) {
            menu_nav_back();
        }
        return;
    }
    if (page->kind == MENU_PAGE_DIALOG) {
        // The knob moves between Cancel and the action, a click does the focused one
        if (key == MENU_KEY_NEXT) {
            frame->softkey = 1;
        }
        else if (key == MENU_KEY_PREV) {
            frame->softkey = 0;
        }
        else if (frame->softkey == 0) {
            menu_nav_back();
        }
        else {
            const menu_row_t *action = nav_action(page);
            if (action != NULL) {
                action->act();
            }
        }
        return;
    }
    // Notes: as on a list, turned up past the top the title is focused (-1), and a click there is Back
    if (frame->focus < 0) {
        if (key == MENU_KEY_NEXT) {
            frame->focus = 0;
        }
        else if (key == MENU_KEY_ENTER) {
            menu_nav_back();
        }
        return;
    }
    uint8_t last = nav_last_first(page);
    if (key == MENU_KEY_NEXT && frame->first < last) {
        frame->first += 1;
    }
    else if (key == MENU_KEY_PREV) {
        if (frame->first > 0) {
            frame->first -= 1;
        }
        else {
            frame->focus = -1;
        }
    }
    else if (key == MENU_KEY_ENTER && frame->first >= last) {
        // At the end a click presses the button
        const menu_row_t *button;
        nav_note_lines(page, &button);
        if (button != NULL) {
            button->act();
        }
    }
}


bool menu_nav_key(menu_key_t key) {
    if (nav_depth == 0) {
        return false;
    }
    frame_t *frame = nav_top();
    if (frame->kind == FRAME_PAGE && frame->page->kind != MENU_PAGE_LIST) {
        nav_page_kind_key(frame, key);
    }
    else if (frame->kind == FRAME_CHOICE) {
        nav_list_key(frame, key, frame->row->count());
    }
    else {
        const menu_row_t *rows[MENU_ROWS_MAX];
        nav_list_key(frame, key, nav_rows(frame->page, rows));
    }
    return nav_depth > 0;
}


// --- The screen

static void nav_value(const menu_row_t *row, char *out) {
    out[0] = '\0';
    if (row->value != NULL) {
        row->value(out, MENU_TEXT);
    }
}


static void nav_screen_list(menu_screen_t *screen, const frame_t *frame) {
    const menu_row_t *rows[MENU_ROWS_MAX];
    uint8_t count = nav_rows(frame->page, rows);
    screen->kind = MENU_SCREEN_LIST;
    for (uint8_t idx = 0; idx < count; idx += 1) {
        const menu_row_t *row = rows[idx];
        snprintf(screen->row_label[idx], MENU_TEXT, "%s", row->label);
        nav_value(row, screen->row_value[idx]);
        screen->row_opens[idx] = row->kind == MENU_ROW_PAGE || row->kind == MENU_ROW_CHOICE ||
                                 (row->kind == MENU_ROW_ACTION && row->opens);
    }
    screen->row_count = count;
}


static void nav_screen_choice(menu_screen_t *screen, const frame_t *frame) {
    const menu_row_t *row = frame->row;
    screen->kind = MENU_SCREEN_LIST;
    screen->choice = true;
    screen->id = row->label;
    snprintf(screen->title, sizeof(screen->title), "%s", row->label);
    int now = row->current();
    int count = row->count();
    for (int idx = 0; idx < count && idx < MENU_ROWS_MAX; idx += 1) {
        snprintf(screen->row_label[idx], MENU_TEXT, "%s", row->option(idx));
        screen->row_chosen[idx] = idx == now;
    }
    screen->row_count = (uint8_t) (count < MENU_ROWS_MAX ? count : MENU_ROWS_MAX);
}


static void nav_screen_notes(menu_screen_t *screen, const frame_t *frame) {
    const menu_row_t *rows[MENU_ROWS_MAX];
    uint8_t count = nav_rows(frame->page, rows);
    screen->kind = MENU_SCREEN_NOTES;
    for (uint8_t idx = 0; idx < count; idx += 1) {
        const menu_row_t *row = rows[idx];
        if (row->kind == MENU_ROW_ACTION) {
            snprintf(screen->button, MENU_TEXT, "%s", row->label);
            continue;
        }
        snprintf(screen->row_label[screen->row_count], MENU_TEXT, "%s", row->label);
        nav_value(row, screen->row_value[screen->row_count]);
        screen->row_count += 1;
    }
    uint8_t last = nav_last_first(frame->page);
    screen->first = frame->first > last ? last : frame->first;
    screen->button_reached = screen->button[0] != '\0' && frame->focus >= 0 && screen->first >= last;
}


static void nav_screen_dialog(menu_screen_t *screen, const frame_t *frame) {
    const menu_row_t *rows[MENU_ROWS_MAX];
    uint8_t count = nav_rows(frame->page, rows);
    screen->kind = MENU_SCREEN_DIALOG;
    for (uint8_t idx = 0; idx < count; idx += 1) {
        const menu_row_t *row = rows[idx];
        if (row->kind == MENU_ROW_ACTION) {
            snprintf(screen->softkey_right, MENU_TEXT, "%s", row->label);
            continue;
        }
        // A message's line: its value when it has one (words that change), else its label
        char value[MENU_TEXT];
        nav_value(row, value);
        snprintf(screen->row_label[screen->row_count], MENU_TEXT, "%s", value[0] != '\0' ? value : row->label);
        screen->row_count += 1;
    }
    snprintf(screen->softkey_left, MENU_TEXT, "Cancel");
    screen->softkey_focus = frame->softkey;
}


static void nav_screen_code(menu_screen_t *screen, const frame_t *frame) {
    const menu_row_t *rows[MENU_ROWS_MAX];
    uint8_t count = nav_rows(frame->page, rows);
    screen->kind = MENU_SCREEN_CODE;
    for (uint8_t idx = 0; idx < count; idx += 1) {
        snprintf(screen->row_label[idx], MENU_TEXT, "%s", rows[idx]->label);
        nav_value(rows[idx], screen->row_value[idx]);
        screen->row_bold[idx] = rows[idx]->bold;
    }
    screen->row_count = count;
    if (frame->page->code != NULL) {
        frame->page->code(screen->code, sizeof(screen->code));
    }
}


void menu_nav_screen(menu_screen_t *screen) {
    memset(screen, 0, sizeof(*screen));
    if (nav_depth == 0) {
        return;
    }
    const frame_t *frame = nav_top();
    screen->focus = frame->focus;
    screen->first = frame->first;
    if (frame->kind == FRAME_CHOICE) {
        screen->title_back = true;
        nav_screen_choice(screen, frame);
        return;
    }
    const menu_page_t *page = frame->page;
    screen->id = page->id;
    if (page->title_now != NULL) {
        page->title_now(screen->title, sizeof(screen->title));
    }
    else {
        snprintf(screen->title, sizeof(screen->title), "%s", page->title);
    }
    bool has_back = nav_depth > 1 || nav_root_back;
    switch (page->kind) {
        case MENU_PAGE_LIST:
            screen->title_back = has_back;
            nav_screen_list(screen, frame);
            break;
        case MENU_PAGE_NOTES:
            screen->title_back = has_back;
            nav_screen_notes(screen, frame);
            break;
        case MENU_PAGE_DIALOG:
            nav_screen_dialog(screen, frame);
            break;
        case MENU_PAGE_CODE:
            nav_screen_code(screen, frame);
            break;
    }
}
