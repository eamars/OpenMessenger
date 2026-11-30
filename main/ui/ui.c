/*
    The UI task: the one task that draws (AGENTS.md). The pager's flow (ADR-001):
    - a new message plays its hello (ten steps of 200 ms); messages that arrive together each get theirs in turn,
      at most UI_HELLOS_WAITING waiting (the rest are kept, unread, and only miss their hello);
    - then the newest fills the screen for 30 s, the rule under the band shortening as they run out; a turn scrolls
      a line and starts the 30 s again; a click or Back leaves at once;
    - then the list, newest first; a turn moves the focus, a click opens the message (no time limit, the whole rule)
      and a click or Back closes it.
    - turned up past the newest message, the list's title is focused, and a click opens the menu (ADR-002, in
      OpenTrickler's faces): Wi-Fi (its card, Set up again asked first, the set-up screen, shown by itself whenever
      the unit waits for the app), Idle after (a choice, stored), Display (the driver's calibration page, ADR-003:
      contrast and gamma, stored), About. On each page a turn up past its first row focuses its "<" title; a click on
      it, or Back, goes up a level.
    - after "Idle after" with no press and no new message, from any screen but the hello, a message shown by itself
      and the set-up, the idle clock (ADR-002) on the negative glass at its own brightness; a turn sets the
      brightness (ten levels, kept), a click or Back wakes the pager to the list, a new message to its hello.
    Gate 1's test screen is shown on the console's `test 1`, until `test 0`.
*/
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "app_cfg.h"
#include "board.h"
#include "clock.h"
#include "clock_face.h"
#include "display.h"
#include "display_settings.h"
#include "figure.h"
#include "font.h"
#include "frame.h"
#include "grey_demo.h"
#include "knob.h"
#include "menu.h"
#include "message_store.h"
#include "mini12864.h"
#include "mini12864_calibrate.h"
#include "text.h"
#include "ui.h"
#include "ui_settings.h"
#include "views.h"
#include "wifi.h"

#define TAG "UI"

// The queue's events: a knob's (knob_event_t, 0 to 3), or a new message with its id above the low byte
#define UI_EVENT_MESSAGE 0x10u
#define UI_EVENT_WIFI 0x11u
#define UI_EVENT_TYPE(event) ((event) & 0xffu)
#define UI_EVENT_ID(event) ((event) >> 8)

#define UI_TICK_MS 50
#define UI_HELLO_STEP_MS 200
#define UI_READ_MS 30000
#define UI_HELLO_STEPS 10

typedef enum {
    UI_LIST = 0,
    UI_HELLO,
    UI_READ,
    UI_TEST,
    UI_MENU,
    UI_IDLE_PAGE,       // "Idle after"'s choice
    UI_WIFI_CARD,
    UI_CONFIRM,
    UI_SETUP,
    UI_ABOUT,
    UI_CLOCK,           // idle
    UI_DISPLAY,         // the driver's calibration page
} ui_screen_t;

// The hello's steps, as OpenTrickler's (its src/menu_view_12864.c) and pager_12864.py's HELLO_STEPS: her top
// (16 stands her on the bottom edge), her pose, the bubble
typedef struct {
    int8_t top;
    uint8_t pose;
    bool words;
} ui_hello_step_t;

static const ui_hello_step_t ui_hello_steps[UI_HELLO_STEPS] = {
    {50, FIGURE_AHEAD, false}, {40, FIGURE_AHEAD, false}, {16, FIGURE_AHEAD, true},
    {16, FIGURE_LEFT, true}, {16, FIGURE_RIGHT, true}, {16, FIGURE_AHEAD, true},
    {16, FIGURE_BLINK, true}, {16, FIGURE_AHEAD, true}, {16, FIGURE_AHEAD, true},
    {40, FIGURE_AHEAD, true},
};

static QueueHandle_t ui_queue;
static ui_state_t ui_state;
static volatile uint32_t ui_handled_count;
static volatile int ui_flip_request = -1;     // -1 none, else the flip asked for
static volatile int ui_test_request = -1;     // -1 none, else the test screen asked on or off
static volatile int ui_contrast_request = -1; // -1 none, else the contrast asked for (not stored)
static volatile int ui_gamma_request = -1;    // -1 none, else the gamma asked for, in hundredths (not stored)

static ui_screen_t ui_screen = UI_LIST;

// The hellos waiting, oldest first, and the one playing
static uint32_t ui_hellos[UI_HELLOS_WAITING];
static size_t ui_hellos_n;
static uint32_t ui_hello_id;
static int ui_hello_step;
static TickType_t ui_hello_at;

// The message shown, its code points and its lines
static message_t ui_read_message;
static uint32_t ui_read_codes[TEXT_MAX_CODES];
static text_line_t ui_read_lines[TEXT_MAX_CODES + 1];
static size_t ui_read_line_count;
static uint32_t ui_read_from[MESSAGE_FROM_MAX];
static size_t ui_read_from_n;
static size_t ui_read_first;
static bool ui_read_from_list;
static TickType_t ui_read_until;

// The list's focus (a message, or VIEWS_TITLE) and its first row shown
static size_t ui_list_focus;
static size_t ui_list_first;

// Wi-Fi as last drawn
static wifi_status_t ui_wifi;

// The stored settings, and each menu page's focus (MENU_TITLE or MENU_CARD_TITLE: its "<" title)
static ui_settings_t ui_settings;
static int ui_menu_focus;
static int ui_choice_focus;
static int ui_choice_first;
static menu_card_focus_t ui_card_focus;
static menu_card_focus_t ui_about_focus;
static bool ui_confirm_setup;

// The idle clock (ADR-002): the backlight's white at each of its levels, each about 1.8 times the last (the eye sees
// ratios); the brightness shown under the time for 2 s after a turn, stored when it goes
#define UI_CLOCK_BAR_MS 2000
#define UI_CLOCK_DRAW_MS 1000
static const uint8_t ui_clock_levels[CLOCK_FACE_LEVELS] = {1, 2, 3, 6, 12, 22, 40, 74, 138, 255};
static TickType_t ui_touched_at;            // the last press or new message
static TickType_t ui_clock_drawn_at;
static TickType_t ui_clock_bar_until;
static bool ui_clock_bar;
static bool ui_clock_unsaved;
static volatile bool ui_idle_request;
static volatile int32_t ui_idle_after_request = -1;
// The demo asked for (tools/grey_demo.c): seconds, 0 none
static volatile uint32_t ui_demo_seconds;
static volatile int ui_demo;
static volatile bool ui_demo_still;
static volatile uint32_t ui_demo_rate;
static volatile bool ui_demo_done;
// The calibration page's words, in the menu's faces
static int ui_calibrate_text(int x, int base, const char *utf8, uint8_t grey, bool bold);
static int ui_calibrate_width(const char *utf8, bool bold);
static const mini12864_text_t ui_calibrate_words = {.draw = ui_calibrate_text, .width = ui_calibrate_width};

// The rows of the list shown: a row needs only the start of its text
#define UI_ROW_CODES 80
static message_t ui_row_message;
static uint32_t ui_row_from[UI_LINES_MAX][MESSAGE_FROM_MAX];
static uint32_t ui_row_text[UI_LINES_MAX][UI_ROW_CODES];


// A mod b, never negative (C's % keeps the sign of a; the mock's Python does not)
static int ui_mod(int32_t a, int b) {
    int r = (int) (a % b);
    return r < 0 ? r + b : r;
}


/*
 * The test screen, as tools/ui_mock/test_12864.py draws it:
 * - the panel's edge, every outer pixel ink: a column or row lost at an edge shows;
 * - a triangle in the top left corner: the picture's way up;
 * - a square for each click, then each Back (nine, then they start again);
 * - a mark on a track at the bottom, a step a detent (fifteen steps, then it starts again);
 * - Claude-chan at the right: she blinks after a click, otherwise she looks ahead, left, right as the knob turns.
 */
static void ui_draw_test(void) {
    frame_clear();
    frame_outline(0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    for (int i = 0; i < 6; i += 1) {
        frame_rect(2, 2 + i, 6 - i, 1, true);
    }
    for (int i = 0; i < (int) (ui_state.clicks % 9); i += 1) {
        frame_rect(12 + i * 5, 3, 3, 3, true);
    }
    for (int i = 0; i < (int) (ui_state.backs % 9); i += 1) {
        frame_rect(12 + i * 5, 9, 3, 3, true);
    }
    frame_rect(4, 58, 60, 1, true);
    frame_rect(4 + ui_mod(ui_state.turns, 15) * 4, 55, 3, 7, true);

    static const figure_pose_t looks[] = {FIGURE_AHEAD, FIGURE_LEFT, FIGURE_RIGHT};
    figure_pose_t pose = looks[ui_mod(ui_state.turns, 3)];
    if (ui_state.any && ui_state.last == KNOB_CLICK) {
        pose = FIGURE_BLINK;
    }
    frame_bits(DISPLAY_WIDTH - FIGURE_SIZE - 2, 14, FIGURE_SIZE, FIGURE_SIZE, figure_pose(pose));
    frame_flush("test");
}


static bool ui_joined(void) {
    return ui_wifi.state == WIFI_JOINED;
}


static bool ui_setting_up(wifi_state_t state) {
    return state == WIFI_SETUP || state == WIFI_SETUP_FAILED;
}


static void ui_draw_list(void) {
    size_t count = message_store_count();
    char what[FRAME_WHAT_MAX];
    if (count == 0) {
        views_empty(ui_wifi.host, ui_joined());
        snprintf(what, sizeof(what), "empty joined=%d", ui_joined() ? 1 : 0);
        frame_flush(what);
        return;
    }
    views_row_t rows[UI_LINES_MAX];
    size_t shown = 0;
    for (size_t idx = 0; idx < (size_t) views_lines && idx < UI_LINES_MAX; idx += 1) {
        if (!message_store_copy(ui_list_first + idx, &ui_row_message)) {
            break;
        }
        views_row_t *row = &rows[shown];
        row->from = ui_row_from[shown];
        row->from_n = text_decode(ui_row_message.from, ui_row_message.from_len, ui_row_from[shown], MESSAGE_FROM_MAX);
        row->text = ui_row_text[shown];
        row->text_n = text_decode(ui_row_message.text, ui_row_message.text_len, ui_row_text[shown], UI_ROW_CODES);
        for (size_t c = 0; c < row->text_n; c += 1) {
            if (ui_row_text[shown][c] == '\n') {
                ui_row_text[shown][c] = ' ';
            }
        }
        row->unread = !ui_row_message.read;
        shown += 1;
    }
    views_list(rows, shown, ui_list_first, ui_list_focus, count, message_store_unread(), ui_joined());
    char focus[12] = "title";
    if (ui_list_focus != VIEWS_TITLE) {
        snprintf(focus, sizeof(focus), "%u", (unsigned) ui_list_focus);
    }
    snprintf(what, sizeof(what), "list focus=%s first=%u joined=%d", focus, (unsigned) ui_list_first,
             ui_joined() ? 1 : 0);
    frame_flush(what);
}


// A page's focus in `what`: "title", or the row's number
static const char *ui_focus_word(int focus, char *out, size_t size) {
    if (focus == MENU_TITLE) {
        return "title";
    }
    snprintf(out, size, "%d", focus);
    return out;
}


static const char *ui_card_word(menu_card_focus_t focus) {
    static const char *const words[] = {"title", "top", "button"};
    return words[focus];
}


static void ui_draw_menu(void) {
    menu_draw_menu(ui_menu_focus, ui_wifi.network, ui_settings.idle_after_s, ui_joined());
    char what[FRAME_WHAT_MAX];
    char focus[8];
    snprintf(what, sizeof(what), "menu focus=%s idle=%lu joined=%d", ui_focus_word(ui_menu_focus, focus, sizeof(focus)),
             (unsigned long) ui_settings.idle_after_s, ui_joined() ? 1 : 0);
    frame_flush(what);
}


static void ui_draw_idle_page(void) {
    menu_draw_idle(ui_settings.idle_after_s, ui_choice_focus, ui_choice_first, ui_joined());
    char what[FRAME_WHAT_MAX];
    char focus[8];
    snprintf(what, sizeof(what), "idle focus=%s first=%d now=%lu joined=%d",
             ui_focus_word(ui_choice_focus, focus, sizeof(focus)), ui_choice_first,
             (unsigned long) ui_settings.idle_after_s, ui_joined() ? 1 : 0);
    frame_flush(what);
}


static void ui_draw_wifi_card(void) {
    int signal = wifi_signal();
    const char *state = wifi_state_name(ui_wifi.state);
    menu_draw_wifi(state, ui_wifi.network, ui_wifi.address, ui_wifi.host, signal, ui_card_focus, ui_joined());
    char what[FRAME_WHAT_MAX];
    snprintf(what, sizeof(what), "wifi focus=%s state=%s signal=%d joined=%d", ui_card_word(ui_card_focus), state,
             signal, ui_joined() ? 1 : 0);
    frame_flush(what);
}


// About's words change with the minute: drawn again each tick, sent only when a page changed
static void ui_draw_about(void) {
    char up[24];
    menu_uptime_words(esp_timer_get_time() / 1000000, up, sizeof(up));
    char unit[8] = "";
    sscanf(ui_wifi.host, "om-%7[^.]", unit);
    const char *version = esp_app_get_description()->version;
    menu_draw_about(version, unit, message_store_count(), MESSAGE_SLOTS, up, ui_about_focus, ui_joined());
    for (char *c = up; *c != '\0'; c += 1) {
        *c = *c == ' ' ? '_' : *c;
    }
    char what[FRAME_WHAT_MAX];
    snprintf(what, sizeof(what), "about focus=%s v=%s up=%s joined=%d", ui_card_word(ui_about_focus), version, up,
             ui_joined() ? 1 : 0);
    frame_flush(what);
}


static void ui_draw_confirm(void) {
    menu_draw_confirm(ui_wifi.network, ui_confirm_setup, ui_joined());
    char what[FRAME_WHAT_MAX];
    snprintf(what, sizeof(what), "confirm setup=%d joined=%d", ui_confirm_setup ? 1 : 0, ui_joined() ? 1 : 0);
    frame_flush(what);
}


// The calibration page's words, in helvR08 or helvB08: drawn straight into the framebuffer, as the driver draws
// the rest of its page
static int ui_calibrate_text(int x, int base, const char *utf8, uint8_t grey, bool bold) {
    return text_draw_pixels(bold ? &font_menu_bold : &font_menu, x, base, utf8, grey);
}


static int ui_calibrate_width(const char *utf8, bool bold) {
    uint32_t codes[48];
    size_t n = text_decode(utf8, strlen(utf8), codes, sizeof(codes) / sizeof(codes[0]));
    return text_width(bold ? &font_menu_bold : &font_menu, codes, n, false);
}


static void ui_draw_display(void) {
    unsigned flags = mini12864_calibrate_draw();
    mini12864_settings_t settings;
    mini12864_get_settings(&settings);
    char what[FRAME_WHAT_MAX];
    snprintf(what, sizeof(what), "display step=%s contrast=%u gamma=%u",
             mini12864_calibrate_step() == MINI12864_STEP_CONTRAST ? "contrast" : "gamma", settings.contrast,
             settings.gamma_x100);
    frame_present(what, flags);
}


// The clock's words as they are drawn, a space as "_" in `what` so it stays words split by spaces
static void ui_underscored(const char *text, char *out, size_t size) {
    strlcpy(out, text[0] != '\0' ? text : "-", size);
    for (char *c = out; *c != '\0'; c += 1) {
        *c = *c == ' ' ? '_' : *c;
    }
}


static void ui_draw_clock(void) {
    static const char *const days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct",
                                         "Nov", "Dec"};
    char hhmm[8] = "--:--";
    char date[16] = "";
    int64_t now = clock_now();
    if (now != 0) {
        time_t t = (time_t) now;
        struct tm local;
        localtime_r(&t, &local);
        snprintf(hhmm, sizeof(hhmm), "%2d:%02d", local.tm_hour, local.tm_min);
        snprintf(date, sizeof(date), "%s %d %s", days[local.tm_wday], local.tm_mday, months[local.tm_mon]);
    }
    int bar = ui_clock_bar ? ui_settings.clock_level : 0;
    size_t unread = message_store_unread();
    clock_face_draw(hhmm, date, unread, ui_joined(), bar);
    char time_word[8];
    char date_word[16];
    ui_underscored(hhmm, time_word, sizeof(time_word));
    ui_underscored(date, date_word, sizeof(date_word));
    char what[FRAME_WHAT_MAX];
    snprintf(what, sizeof(what), "clock time=%s date=%s new=%u joined=%d bar=%d", time_word, date_word,
             (unsigned) unread, ui_joined() ? 1 : 0, bar);
    frame_flush(what);
    ui_clock_drawn_at = xTaskGetTickCount();
}


// The backlight at the clock's level; the knob's LEDs with it, never brighter than by day
static void ui_clock_leds(void) {
    uint32_t level = ui_clock_levels[ui_settings.clock_level - 1];
    uint32_t day = APP_KNOB_LED_COLOUR & 0xffu;
    uint32_t knob = level < day ? level : day;
    board_leds_set(level * 0x010101u, knob * 0x010101u, knob * 0x010101u);
}


static void ui_save_clock_level(void) {
    if (ui_clock_unsaved) {
        ui_clock_unsaved = false;
        ui_settings_save(&ui_settings);
    }
}


static void ui_enter_clock(void) {
    ui_screen = UI_CLOCK;
    ui_clock_bar = false;
    frame_set_glass(false);
    ui_clock_leds();
    ui_draw_clock();
}


// Awake: the glass bright and the backlight full again, the level kept; the caller shows what follows
static void ui_leave_clock(void) {
    ui_save_clock_level();
    ui_clock_bar = false;
    ui_touched_at = xTaskGetTickCount();
    ui_screen = UI_LIST;
    frame_set_glass(APP_DISPLAY_BRIGHT);
    board_leds_set(APP_BACKLIGHT_COLOUR, APP_KNOB_LED_COLOUR, APP_KNOB_LED_COLOUR);
}


// Whether the pager goes idle now: "Idle after" untouched, and not over a hello, a message shown by itself (it has
// its 30 s), the set-up (a person is at it with a phone) or the test screen
static bool ui_idle_due(TickType_t now) {
    if (ui_settings.idle_after_s == 0) {
        return false;
    }
    switch (ui_screen) {
        case UI_HELLO:
        case UI_SETUP:
        case UI_TEST:
        case UI_CLOCK:
            return false;
        case UI_DISPLAY:
            // Left on the calibration page: what was set is undone, as Back would, before the clock
            break;
        case UI_READ:
            if (!ui_read_from_list) {
                return false;
            }
            break;
        default:
            break;
    }
    return now - ui_touched_at >= pdMS_TO_TICKS(ui_settings.idle_after_s * 1000u);
}


static void ui_draw_setup(void) {
    bool failed = ui_wifi.state == WIFI_SETUP_FAILED;
    bool qr = menu_draw_setup(ui_wifi.setup_name, ui_wifi.pop, failed);
    char what[FRAME_WHAT_MAX];
    snprintf(what, sizeof(what), "setup failed=%d qr=%d", failed ? 1 : 0, qr ? 1 : 0);
    frame_flush(what);
}


// The rule's length: the share of the 30 s left, as the mock rounds it; the whole rule when opened from the list
static int ui_read_rule(void) {
    if (ui_read_from_list) {
        return DISPLAY_WIDTH;
    }
    int32_t left_ms = (int32_t) pdTICKS_TO_MS(ui_read_until - xTaskGetTickCount());
    left_ms = left_ms < 0 ? 0 : left_ms;
    return (int) rint((double) DISPLAY_WIDTH * (double) left_ms / (double) UI_READ_MS);
}


static void ui_draw_read(void) {
    int rule = ui_read_rule();
    char time[16];
    clock_format(ui_read_message.time, time, sizeof(time));
    views_read(ui_read_from, ui_read_from_n, time, ui_read_codes, ui_read_lines, ui_read_line_count, ui_read_first,
               rule, ui_joined());
    // The time as one word ("21_Nov"), "-" for none, so `what` stays words split by spaces
    char time_word[16];
    strlcpy(time_word, time[0] ? time : "-", sizeof(time_word));
    for (char *c = time_word; *c != '\0'; c += 1) {
        *c = *c == ' ' ? '_' : *c;
    }
    char what[FRAME_WHAT_MAX];
    snprintf(what, sizeof(what), "read id=%lu first=%u rule=%d time=%s joined=%d", (unsigned long) ui_read_message.id,
             (unsigned) ui_read_first, rule, time_word, ui_joined() ? 1 : 0);
    frame_flush(what);
}


static void ui_draw_hello(void) {
    const ui_hello_step_t *step = &ui_hello_steps[ui_hello_step];
    views_hello(step->top, step->pose, step->words);
    char what[FRAME_WHAT_MAX];
    snprintf(what, sizeof(what), "hello id=%lu step=%d", (unsigned long) ui_hello_id, ui_hello_step);
    frame_flush(what);
}


// The list, its focus on a message or on its title (VIEWS_TITLE: so it is with no message), the focused row shown
static void ui_show_list(size_t focus) {
    size_t count = message_store_count();
    ui_screen = UI_LIST;
    if (count == 0 || focus == VIEWS_TITLE) {
        ui_list_focus = VIEWS_TITLE;
        if (ui_list_first >= count) {
            ui_list_first = 0;
        }
        ui_draw_list();
        return;
    }
    ui_list_focus = focus < count ? focus : count - 1;
    if (ui_list_focus < ui_list_first || ui_list_first >= count) {
        ui_list_first = ui_list_focus;
    }
    if (ui_list_focus >= ui_list_first + (size_t) views_lines) {
        ui_list_first = ui_list_focus - (size_t) views_lines + 1;
    }
    ui_draw_list();
}


// A message full screen: wrapped once, marked read
static void ui_show_read(size_t index, bool from_list) {
    if (!message_store_copy(index, &ui_read_message)) {
        ui_show_list(0);
        return;
    }
    ui_screen = UI_READ;
    ui_read_from_n = text_decode(ui_read_message.from, ui_read_message.from_len, ui_read_from, MESSAGE_FROM_MAX);
    size_t n = text_decode(ui_read_message.text, ui_read_message.text_len, ui_read_codes, TEXT_MAX_CODES);
    // The text's width as the mock's read_view gives it: up to the bar's margin, less the left pixel
    ui_read_line_count = text_wrap(&font_body, ui_read_codes, n, DISPLAY_WIDTH - 3 - 2 - 1, ui_read_lines,
                                   sizeof(ui_read_lines) / sizeof(ui_read_lines[0]));
    ui_read_first = 0;
    ui_read_from_list = from_list;
    ui_read_until = xTaskGetTickCount() + pdMS_TO_TICKS(UI_READ_MS);
    message_store_mark_read(ui_read_message.id);
    ui_draw_read();
}


static void ui_start_hello(void) {
    ui_hello_id = ui_hellos[0];
    ui_hellos_n -= 1;
    memmove(ui_hellos, ui_hellos + 1, ui_hellos_n * sizeof(ui_hellos[0]));
    int index = message_store_index(ui_hello_id);
    if (index < 0 || !message_store_copy((size_t) index, &ui_row_message)) {
        ui_hello_id = 0;
        return;
    }
    uint32_t from[MESSAGE_FROM_MAX];
    size_t from_n = text_decode(ui_row_message.from, ui_row_message.from_len, from, MESSAGE_FROM_MAX);
    views_hello_bubble(from, from_n);
    ui_screen = UI_HELLO;
    ui_hello_step = 0;
    ui_hello_at = xTaskGetTickCount();
    ui_draw_hello();
}


// After a hello: the next waiting hello, or the newest message
static void ui_after_hello(void) {
    while (ui_hellos_n > 0) {
        ui_start_hello();
        if (ui_screen == UI_HELLO && ui_hello_id != 0) {
            return;
        }
    }
    ui_show_read(0, false);
}


static void ui_show_menu(int focus) {
    ui_screen = UI_MENU;
    ui_menu_focus = focus;
    ui_draw_menu();
}


// The menu's Wi-Fi: the set-up while the unit waits for the app, else its card
static void ui_show_wifi_card(menu_card_focus_t focus) {
    if (ui_setting_up(ui_wifi.state)) {
        ui_screen = UI_SETUP;
        ui_draw_setup();
        return;
    }
    ui_screen = UI_WIFI_CARD;
    ui_card_focus = focus;
    ui_draw_wifi_card();
}


// "Idle after"'s page: the focus on the stored choice, shown
static void ui_show_idle_page(void) {
    int now = menu_idle_index(ui_settings.idle_after_s);
    ui_screen = UI_IDLE_PAGE;
    ui_choice_focus = now >= 0 ? now : 0;
    ui_choice_first = ui_choice_focus < MENU_LIST_ROWS ? 0 : ui_choice_focus - MENU_LIST_ROWS + 1;
    ui_draw_idle_page();
}


// A turn on a page of rows: up past the first focuses its title, down stops at the last. Returns the new focus
static int ui_turn(int focus, int rows, knob_event_t event) {
    if (event == KNOB_CW) {
        return focus + 1 < rows ? focus + 1 : focus;
    }
    return focus == MENU_TITLE ? MENU_TITLE : focus - 1;
}


// A turn on a card: its title, its top, its button when it has one
static menu_card_focus_t ui_card_turn(menu_card_focus_t focus, bool button, knob_event_t event) {
    menu_card_focus_t last = button ? MENU_CARD_BUTTON : MENU_CARD_TOP;
    if (event == KNOB_CW) {
        return focus < last ? (menu_card_focus_t) (focus + 1) : focus;
    }
    return focus > MENU_CARD_TITLE ? (menu_card_focus_t) (focus - 1) : focus;
}


static void ui_take_menu_knob(knob_event_t event) {
    bool turn = event == KNOB_CW || event == KNOB_CCW;
    switch (ui_screen) {
        case UI_MENU:
            if (turn) {
                ui_menu_focus = ui_turn(ui_menu_focus, MENU_ROWS, event);
                ui_draw_menu();
            }
            else if (event == KNOB_BACK || ui_menu_focus == MENU_TITLE) {
                ui_show_list(VIEWS_TITLE);
            }
            else if (ui_menu_focus == MENU_ROW_WIFI) {
                ui_show_wifi_card(MENU_CARD_TOP);
            }
            else if (ui_menu_focus == MENU_ROW_IDLE) {
                ui_show_idle_page();
            }
            else if (ui_menu_focus == MENU_ROW_DISPLAY) {
                ui_screen = UI_DISPLAY;
                mini12864_calibrate_begin(&ui_calibrate_words);
                ui_draw_display();
            }
            else {
                ui_screen = UI_ABOUT;
                ui_about_focus = MENU_CARD_TOP;
                ui_draw_about();
            }
            break;
        case UI_IDLE_PAGE:
            if (turn) {
                ui_choice_focus = ui_turn(ui_choice_focus, MENU_IDLE_CHOICES, event);
                if (ui_choice_focus != MENU_TITLE && ui_choice_focus < ui_choice_first) {
                    ui_choice_first = ui_choice_focus;
                }
                if (ui_choice_focus >= ui_choice_first + MENU_LIST_ROWS) {
                    ui_choice_first = ui_choice_focus - MENU_LIST_ROWS + 1;
                }
                ui_draw_idle_page();
                break;
            }
            if (event == KNOB_CLICK && ui_choice_focus != MENU_TITLE) {
                ui_settings.idle_after_s = menu_idle_seconds(ui_choice_focus);
                ui_settings_save(&ui_settings);
            }
            ui_show_menu(MENU_ROW_IDLE);
            break;
        case UI_WIFI_CARD:
            if (turn) {
                ui_card_focus = ui_card_turn(ui_card_focus, true, event);
                ui_draw_wifi_card();
            }
            else if (event == KNOB_BACK || ui_card_focus == MENU_CARD_TITLE) {
                ui_show_menu(MENU_ROW_WIFI);
            }
            else if (ui_card_focus == MENU_CARD_BUTTON) {
                ui_screen = UI_CONFIRM;
                ui_confirm_setup = false;       // it opens on Cancel
                ui_draw_confirm();
            }
            break;
        case UI_CONFIRM:
            if (turn) {
                ui_confirm_setup = event == KNOB_CW;
                ui_draw_confirm();
                break;
            }
            if (event == KNOB_CLICK && ui_confirm_setup) {
                // The set-up screen follows when the service starts waiting for the app
                wifi_request_setup();
            }
            ui_show_wifi_card(MENU_CARD_BUTTON);
            break;
        case UI_ABOUT:
            if (turn) {
                ui_about_focus = ui_card_turn(ui_about_focus, false, event);
                ui_draw_about();
            }
            else if (event == KNOB_BACK || ui_about_focus == MENU_CARD_TITLE) {
                ui_show_menu(MENU_ROW_ABOUT);
            }
            break;
        case UI_DISPLAY: {
            static const mini12864_key_t keys[] = {
                [KNOB_CW] = MINI12864_KEY_CW, [KNOB_CCW] = MINI12864_KEY_CCW,
                [KNOB_CLICK] = MINI12864_KEY_CLICK, [KNOB_BACK] = MINI12864_KEY_BACK,
            };
            mini12864_calibrate_result_t result = mini12864_calibrate_key(keys[event]);
            if (result == MINI12864_CALIBRATE_OPEN) {
                ui_draw_display();
                break;
            }
            if (result == MINI12864_CALIBRATE_KEPT) {
                mini12864_settings_t settings;
                mini12864_get_settings(&settings);
                display_settings_save(&settings);
            }
            ui_show_menu(MENU_ROW_DISPLAY);
            break;
        }
        default:
            break;
    }
}


static void ui_take_knob(knob_event_t event) {
    switch (event) {
        case KNOB_CW:
            ui_state.turns += 1;
            break;
        case KNOB_CCW:
            ui_state.turns -= 1;
            break;
        case KNOB_CLICK:
            ui_state.clicks += 1;
            break;
        case KNOB_BACK:
            ui_state.backs += 1;
            break;
        default:
            return;
    }
    ui_state.last = event;
    ui_state.any = true;
    ui_touched_at = xTaskGetTickCount();

    switch (ui_screen) {
        case UI_CLOCK:
            if (event == KNOB_CW || event == KNOB_CCW) {
                int level = (int) ui_settings.clock_level + (event == KNOB_CW ? 1 : -1);
                if (level >= 1 && level <= CLOCK_FACE_LEVELS) {
                    ui_settings.clock_level = (uint8_t) level;
                    ui_clock_unsaved = true;
                    ui_clock_leds();
                }
                ui_clock_bar = true;
                ui_clock_bar_until = xTaskGetTickCount() + pdMS_TO_TICKS(UI_CLOCK_BAR_MS);
                ui_draw_clock();
            }
            else {
                // The press only wakes the pager
                ui_leave_clock();
                ui_show_list(0);
            }
            break;
        case UI_TEST:
            ui_draw_test();
            break;
        case UI_HELLO:
            break;          // 2 s: the knob waits for her
        case UI_READ: {
            size_t last_first = ui_read_line_count > (size_t) views_lines ? ui_read_line_count - views_lines : 0;
            if (event == KNOB_CW || event == KNOB_CCW) {
                if (event == KNOB_CW && ui_read_first < last_first) {
                    ui_read_first += 1;
                }
                if (event == KNOB_CCW && ui_read_first > 0) {
                    ui_read_first -= 1;
                }
                ui_read_until = xTaskGetTickCount() + pdMS_TO_TICKS(UI_READ_MS);
                ui_draw_read();
            }
            else {
                int index = message_store_index(ui_read_message.id);
                ui_show_list(ui_read_from_list && index >= 0 ? (size_t) index : 0);
            }
            break;
        }
        case UI_MENU:
        case UI_IDLE_PAGE:
        case UI_WIFI_CARD:
        case UI_CONFIRM:
        case UI_ABOUT:
        case UI_DISPLAY:
            ui_take_menu_knob(event);
            break;
        case UI_SETUP:
            if (event == KNOB_CLICK || event == KNOB_BACK) {
                ui_show_list(VIEWS_TITLE);
            }
            break;
        case UI_LIST:
        default: {
            // The title above the newest message: a turn up past it focuses the title, which opens the menu
            size_t count = message_store_count();
            bool title = ui_list_focus == VIEWS_TITLE;
            if (event == KNOB_CW && count > 0 && (title || ui_list_focus + 1 < count)) {
                ui_show_list(title ? 0 : ui_list_focus + 1);
            }
            else if (event == KNOB_CCW && !title) {
                ui_show_list(ui_list_focus == 0 ? VIEWS_TITLE : ui_list_focus - 1);
            }
            else if (event == KNOB_CLICK) {
                if (title) {
                    ui_show_menu(MENU_ROW_WIFI);
                }
                else {
                    ui_show_read(ui_list_focus, true);
                }
            }
            break;
        }
    }
}


static void ui_take_message(uint32_t id) {
    if (ui_hellos_n < UI_HELLOS_WAITING) {
        ui_hellos[ui_hellos_n++] = id;
    }
    else {
        ESP_LOGW(TAG, "%lu: %d hellos already waiting, it is kept without one", (unsigned long) id,
                 UI_HELLOS_WAITING);
    }
    ui_touched_at = xTaskGetTickCount();
    if (ui_screen == UI_CLOCK) {
        ui_leave_clock();
    }
    if (ui_screen != UI_HELLO && ui_screen != UI_TEST) {
        ui_after_hello();
    }
}


// Wi-Fi changed: the set-up screen when the unit starts waiting for the app (not over a hello or a message), the
// list once it has joined from it, otherwise the screen drawn again for its mark and values
static void ui_redraw(void);


static void ui_take_wifi(void) {
    wifi_state_t was = ui_wifi.state;
    wifi_get_status(&ui_wifi);
    if (ui_screen == UI_CLOCK && ui_setting_up(ui_wifi.state) && !ui_setting_up(was)) {
        ui_leave_clock();
    }
    bool quiet = ui_screen != UI_HELLO && ui_screen != UI_READ && ui_screen != UI_TEST;
    if (ui_setting_up(ui_wifi.state) && quiet && (!ui_setting_up(was) || ui_screen == UI_SETUP)) {
        ui_screen = UI_SETUP;
        ui_draw_setup();
        return;
    }
    if (ui_screen == UI_SETUP && !ui_setting_up(ui_wifi.state)) {
        if (ui_wifi.state == WIFI_JOINED) {
            ui_show_list(0);
        }
        return;
    }
    if (ui_screen != UI_DISPLAY && ui_screen != UI_HELLO && ui_screen != UI_TEST) {
        ui_redraw();
    }
}


// The screen shown, drawn again: after Wi-Fi changed, or a demo drew over it
static void ui_redraw(void) {
    switch (ui_screen) {
        case UI_LIST:
            ui_draw_list();
            break;
        case UI_MENU:
            ui_draw_menu();
            break;
        case UI_IDLE_PAGE:
            ui_draw_idle_page();
            break;
        case UI_WIFI_CARD:
            ui_draw_wifi_card();
            break;
        case UI_CONFIRM:
            ui_draw_confirm();
            break;
        case UI_ABOUT:
            ui_draw_about();
            break;
        case UI_READ:
            ui_draw_read();
            break;
        case UI_CLOCK:
            ui_draw_clock();
            break;
        case UI_DISPLAY:
            ui_draw_display();
            break;
        case UI_HELLO:
            ui_draw_hello();
            break;
        case UI_SETUP:
            ui_draw_setup();
            break;
        case UI_TEST:
            ui_draw_test();
            break;
        default:
            break;
    }
}


// What changes with time: the hello's steps, the message's 30 s, About's minutes, the clock, going idle
static void ui_tick(void) {
    TickType_t now = xTaskGetTickCount();
    if (ui_screen == UI_HELLO && now - ui_hello_at >= pdMS_TO_TICKS(UI_HELLO_STEP_MS)) {
        ui_hello_at += pdMS_TO_TICKS(UI_HELLO_STEP_MS);
        ui_hello_step += 1;
        if (ui_hello_step >= UI_HELLO_STEPS) {
            ui_after_hello();
        }
        else {
            ui_draw_hello();
        }
    }
    else if (ui_screen == UI_ABOUT) {
        ui_draw_about();
    }
    else if (ui_screen == UI_CLOCK) {
        if (ui_clock_bar && (int32_t) (ui_clock_bar_until - now) <= 0) {
            ui_clock_bar = false;
            ui_save_clock_level();
            ui_draw_clock();
        }
        else if (now - ui_clock_drawn_at >= pdMS_TO_TICKS(UI_CLOCK_DRAW_MS)) {
            ui_draw_clock();
        }
    }
    else if (ui_screen == UI_READ && !ui_read_from_list) {
        if ((int32_t) (ui_read_until - now) <= 0) {
            ui_show_list(0);
        }
        else {
            ui_draw_read();
        }
    }
    if (ui_idle_due(xTaskGetTickCount())) {
        if (ui_screen == UI_DISPLAY) {
            mini12864_calibrate_key(MINI12864_KEY_BACK);
        }
        ui_enter_clock();
    }
}


// A knob event for a demo: the queue's first, when it is one (a new message waits for the UI)
static bool ui_probe_knob(knob_event_t *event) {
    uint32_t taken;
    if (xQueuePeek(ui_queue, &taken, 0) != pdTRUE || UI_EVENT_TYPE(taken) > KNOB_BACK) {
        return false;
    }
    xQueueReceive(ui_queue, &taken, 0);
    ui_handled_count += 1;
    *event = (knob_event_t) UI_EVENT_TYPE(taken);
    return true;
}


// A demo wakes the pager as a press would: under the idle clock's dim backlight its grey would be faint
static void ui_probe_wake(void) {
    if (ui_screen == UI_CLOCK) {
        ui_leave_clock();
        ui_show_list(0);
    }
}


static void ui_take_requests(void) {
    int flip = ui_flip_request;
    if (flip >= 0) {
        ui_flip_request = -1;
        ui_state.flipped = flip == 1;
        // The driver sends every page again
        mini12864_set_flipped(ui_state.flipped);
    }
    int contrast = ui_contrast_request;
    int gamma = ui_gamma_request;
    if (contrast >= 0 || gamma >= 0) {
        ui_contrast_request = -1;
        ui_gamma_request = -1;
        mini12864_settings_t settings;
        mini12864_get_settings(&settings);
        settings.contrast = contrast >= 0 ? (uint8_t) contrast : settings.contrast;
        settings.gamma_x100 = gamma >= 0 ? (uint16_t) gamma : settings.gamma_x100;
        mini12864_set_settings(&settings);
        // The gamma applies from the next present: the screen drawn again with it
        ui_redraw();
    }
    int test = ui_test_request;
    if (test >= 0) {
        ui_test_request = -1;
        ui_state.test = test == 1;
        if (ui_screen == UI_CLOCK) {
            ui_leave_clock();
        }
        if (ui_state.test) {
            ui_state.turns = 0;
            ui_state.clicks = 0;
            ui_state.backs = 0;
            ui_state.any = false;
            ui_screen = UI_TEST;
            ui_draw_test();
        }
        else {
            ui_show_list(0);
        }
    }
    int32_t idle_after = ui_idle_after_request;
    if (idle_after >= 0) {
        ui_idle_after_request = -1;
        ui_settings.idle_after_s = (uint32_t) idle_after;
        ui_settings_save(&ui_settings);
        ui_touched_at = xTaskGetTickCount();
        if (ui_screen == UI_MENU) {
            ui_draw_menu();
        }
    }
    if (ui_demo_seconds > 0) {
        ui_probe_wake();
        grey_demo_run(ui_demo_seconds, (grey_demo_t) ui_demo, ui_demo_still, ui_demo_rate, ui_probe_knob);
        ui_demo_seconds = 0;
        ui_demo_done = true;
        ui_touched_at = xTaskGetTickCount();
        ui_redraw();
    }
    if (ui_idle_request) {
        ui_idle_request = false;
        if (ui_screen != UI_HELLO && ui_screen != UI_SETUP && ui_screen != UI_TEST && ui_screen != UI_CLOCK) {
            ui_enter_clock();
        }
    }
}


static void ui_task(void *arg) {
    wifi_get_status(&ui_wifi);
    ui_touched_at = xTaskGetTickCount();
    ui_show_list(0);
    while (true) {
        uint32_t event;
        if (xQueueReceive(ui_queue, &event, pdMS_TO_TICKS(UI_TICK_MS)) == pdTRUE) {
            if (UI_EVENT_TYPE(event) == UI_EVENT_MESSAGE) {
                ui_take_message(UI_EVENT_ID(event));
            }
            else if (UI_EVENT_TYPE(event) == UI_EVENT_WIFI) {
                ui_take_wifi();
            }
            else {
                ui_take_knob((knob_event_t) UI_EVENT_TYPE(event));
                ui_handled_count += 1;
            }
        }
        ui_tick();
        ui_take_requests();
        ui_state.hellos_waiting = (uint32_t) ui_hellos_n;
        ui_state.idle_after_s = ui_settings.idle_after_s;
        ui_state.clock_level = ui_settings.clock_level;
    }
}


esp_err_t ui_start(bool flipped) {
    memset(&ui_state, 0, sizeof(ui_state));
    ui_state.flipped = flipped;
    ESP_RETURN_ON_ERROR(figure_init(), TAG, "the figure");
    ESP_RETURN_ON_ERROR(font_init(), TAG, "the fonts");
    ESP_RETURN_ON_ERROR(views_init(), TAG, "the grid");
    ESP_RETURN_ON_ERROR(menu_init(), TAG, "the menu's grid");
    ui_settings_load(&ui_settings);
    ESP_RETURN_ON_FALSE(views_lines <= UI_LINES_MAX, ESP_ERR_INVALID_SIZE, TAG, "%d lines a screen", views_lines);
    mini12864_settings_t display;
    display_settings_load(&display);
    ESP_RETURN_ON_ERROR(display_init(&display, flipped), TAG, "the panel");
    ESP_RETURN_ON_ERROR(frame_init(), TAG, "LVGL");
    frame_set_glass(APP_DISPLAY_BRIGHT);
    ui_queue = xQueueCreate(UI_QUEUE_LENGTH, sizeof(uint32_t));
    ESP_RETURN_ON_FALSE(ui_queue != NULL, ESP_ERR_NO_MEM, TAG, "queue");
    ESP_RETURN_ON_ERROR(knob_init(ui_queue), TAG, "the knob");
    BaseType_t made = xTaskCreate(ui_task, "ui", UI_TASK_STACK, NULL, UI_TASK_PRIORITY, NULL);
    ESP_RETURN_ON_FALSE(made == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    return ESP_OK;
}


void ui_on_message(uint32_t id) {
    uint32_t event = UI_EVENT_MESSAGE | (id << 8);
    if (xQueueSend(ui_queue, &event, pdMS_TO_TICKS(100)) != pdTRUE) {
        ESP_LOGW(TAG, "%lu: the UI's queue is full; the message is kept without its hello", (unsigned long) id);
    }
}


void ui_on_wifi(void) {
    uint32_t event = UI_EVENT_WIFI;
    xQueueSend(ui_queue, &event, pdMS_TO_TICKS(100));
}


void ui_get_state(ui_state_t *state) {
    *state = ui_state;
}


uint32_t ui_handled(void) {
    return ui_handled_count;
}


void ui_request_flip(bool flipped) {
    ui_flip_request = flipped ? 1 : 0;
}


void ui_request_test(bool on) {
    ui_test_request = on ? 1 : 0;
}


void ui_request_idle(void) {
    ui_idle_request = true;
}


bool ui_request_idle_after(uint32_t seconds) {
    if (menu_idle_index(seconds) < 0) {
        return false;
    }
    ui_idle_after_request = (int32_t) seconds;
    return true;
}


void ui_request_demo(uint32_t seconds, int demo, bool still, uint32_t rate) {
    ui_demo_done = false;
    ui_demo = demo;
    ui_demo_still = still;
    ui_demo_rate = rate;
    ui_demo_seconds = seconds;
}


bool ui_demo_finished(void) {
    return ui_demo_done;
}


void ui_request_display(int contrast, int gamma_x100) {
    ui_gamma_request = gamma_x100;
    ui_contrast_request = contrast;
}
