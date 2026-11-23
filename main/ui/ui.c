/*
    The UI task: the one task that draws (AGENTS.md). The pager's flow (ADR-001):
    - a new message plays its hello (ten steps of 200 ms); messages that arrive together each get theirs in turn,
      at most UI_HELLOS_WAITING waiting (the rest are kept, unread, and only miss their hello);
    - then the newest fills the screen for 30 s, the rule under the band shortening as they run out; a turn scrolls
      a line and starts the 30 s again; a click or Back leaves at once;
    - then the list, newest first; a turn moves the focus, a click opens the message (no time limit, the whole rule)
      and a click or Back closes it.
    - turned up past the newest message, the list's title is focused, and a click opens Settings (the network, the
      unit's name and address, Set up Wi-Fi again; the owner, 2026-11-23, in place of a Wi-Fi row ending the list),
      a confirmation before a new set-up, and the set-up screen, shown by itself whenever the unit waits for the app.
    Gate 1's test screen is shown on the console's `test 1`, until `test 0`.
*/
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "esp_check.h"
#include "esp_log.h"

#include "app_cfg.h"
#include "clock.h"
#include "display.h"
#include "figure.h"
#include "font.h"
#include "frame.h"
#include "knob.h"
#include "message_store.h"
#include "text.h"
#include "ui.h"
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
    UI_SETTINGS,
    UI_CONFIRM,
    UI_SETUP,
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

// Wi-Fi as last drawn, and the confirmation's focus
static wifi_status_t ui_wifi;
static bool ui_confirm_setup;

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


static void ui_draw_settings(void) {
    views_settings(ui_wifi.network, ui_wifi.host, ui_wifi.address, ui_joined());
    char what[FRAME_WHAT_MAX];
    snprintf(what, sizeof(what), "settings joined=%d", ui_joined() ? 1 : 0);
    frame_flush(what);
}


static void ui_draw_confirm(void) {
    views_confirm(ui_wifi.network, ui_joined(), ui_confirm_setup);
    char what[FRAME_WHAT_MAX];
    snprintf(what, sizeof(what), "confirm setup=%d joined=%d", ui_confirm_setup ? 1 : 0, ui_joined() ? 1 : 0);
    frame_flush(what);
}


static void ui_draw_setup(void) {
    bool failed = ui_wifi.state == WIFI_SETUP_FAILED;
    bool qr = views_setup(ui_wifi.setup_name, ui_wifi.pop, failed);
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


// The title's click: the set-up while the unit waits for the app, else Settings
static void ui_open_settings(void) {
    if (ui_setting_up(ui_wifi.state)) {
        ui_screen = UI_SETUP;
        ui_draw_setup();
    }
    else {
        ui_screen = UI_SETTINGS;
        ui_draw_settings();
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

    switch (ui_screen) {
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
        case UI_SETTINGS:
            if (event == KNOB_CLICK) {
                ui_screen = UI_CONFIRM;
                ui_confirm_setup = false;       // it opens on Cancel
                ui_draw_confirm();
            }
            else if (event == KNOB_BACK) {
                ui_show_list(VIEWS_TITLE);
            }
            break;
        case UI_CONFIRM:
            if (event == KNOB_CW || event == KNOB_CCW) {
                ui_confirm_setup = event == KNOB_CW;
                ui_draw_confirm();
            }
            else {
                if (event == KNOB_CLICK && ui_confirm_setup) {
                    // The set-up screen follows when the service starts waiting for the app
                    wifi_request_setup();
                }
                ui_screen = UI_SETTINGS;
                ui_draw_settings();
            }
            break;
        case UI_SETUP:
            if (event == KNOB_CLICK || event == KNOB_BACK) {
                ui_show_list(VIEWS_TITLE);
            }
            break;
        case UI_LIST:
        default: {
            // The title above the newest message: a turn up past it focuses the title, which opens Settings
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
                    ui_open_settings();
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
    if (ui_screen != UI_HELLO && ui_screen != UI_TEST) {
        ui_after_hello();
    }
}


// Wi-Fi changed: the set-up screen when the unit starts waiting for the app (not over a hello or a message), the
// list once it has joined from it, otherwise the screen drawn again for its mark and values
static void ui_take_wifi(void) {
    wifi_state_t was = ui_wifi.state;
    wifi_get_status(&ui_wifi);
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
    switch (ui_screen) {
        case UI_LIST:
            ui_draw_list();
            break;
        case UI_SETTINGS:
            ui_draw_settings();
            break;
        case UI_CONFIRM:
            ui_draw_confirm();
            break;
        case UI_READ:
            ui_draw_read();
            break;
        default:
            break;
    }
}


// What changes with time: the hello's steps, the message's 30 s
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
    else if (ui_screen == UI_READ && !ui_read_from_list) {
        if ((int32_t) (ui_read_until - now) <= 0) {
            ui_show_list(0);
        }
        else {
            ui_draw_read();
        }
    }
}


static void ui_take_requests(void) {
    int flip = ui_flip_request;
    if (flip >= 0) {
        ui_flip_request = -1;
        ui_state.flipped = flip == 1;
        display_set_flipped(ui_state.flipped);
        // The panel's memory was written for the other way round: send every page again
        uint8_t rows[DISPLAY_FRAME_BYTES];
        frame_copy(rows, NULL);
        display_send_pages(rows, DISPLAY_ALL_PAGES);
    }
    int test = ui_test_request;
    if (test >= 0) {
        ui_test_request = -1;
        ui_state.test = test == 1;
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
}


static void ui_task(void *arg) {
    wifi_get_status(&ui_wifi);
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
    }
}


esp_err_t ui_start(bool flipped) {
    memset(&ui_state, 0, sizeof(ui_state));
    ui_state.flipped = flipped;
    ESP_RETURN_ON_ERROR(figure_init(), TAG, "the figure");
    ESP_RETURN_ON_ERROR(font_init(), TAG, "the fonts");
    ESP_RETURN_ON_ERROR(views_init(), TAG, "the grid");
    ESP_RETURN_ON_FALSE(views_lines <= UI_LINES_MAX, ESP_ERR_INVALID_SIZE, TAG, "%d lines a screen", views_lines);
    frame_init();
    ESP_RETURN_ON_ERROR(display_init(flipped), TAG, "the panel");
    display_invert(APP_DISPLAY_BRIGHT);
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
