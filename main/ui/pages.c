/*
    The pager's menu as pages of OpenTrickler's menu system (components/menu12864): tables of rows whose values are
    read when drawn. The navigator keeps what is open and where the focus is; the view draws it; this module says what
    the screen shows, in words, for a snap.
*/
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_timer.h"

#include "doom_slot.h"
#include "frame.h"
#include "menu_nav.h"
#include "menu_view.h"
#include "message_store.h"
#include "pages.h"
#include "wifi.h"

#define TAG "Pages"

static const pages_ui_t *pages_ui;
// What the pages show, read when they are drawn
static wifi_status_t pages_wifi;
static int pages_signal;
static bool pages_setup_only;

static const struct {
    uint32_t seconds;
    const char *words;
} pages_idle_choices[PAGES_IDLE_CHOICES] = {
    {30, "30 s"}, {60, "1 min"}, {300, "5 min"}, {900, "15 min"}, {3600, "1 hour"}, {0, "Never"},
};

static const char *const pages_bars[] = {"         ##", "         ##", "      ## ##", "      ## ##", "   ## ## ##",
                                         "   ## ## ##", "## ## ## ##", "## ## ## ##"};


uint32_t pages_idle_seconds(int index) {
    return index >= 0 && index < PAGES_IDLE_CHOICES ? pages_idle_choices[index].seconds : 0;
}


int pages_idle_index(uint32_t seconds) {
    for (int idx = 0; idx < PAGES_IDLE_CHOICES; idx += 1) {
        if (pages_idle_choices[idx].seconds == seconds) {
            return idx;
        }
    }
    return -1;
}


void pages_uptime_words(int64_t seconds, char *out, size_t size) {
    long minutes = (long) (seconds / 60);
    if (minutes >= 24 * 60) {
        snprintf(out, size, "%ld d %ld h", minutes / (24 * 60), minutes / 60 % 24);
    }
    else if (minutes >= 60) {
        snprintf(out, size, "%ld h %ld min", minutes / 60, minutes % 60);
    }
    else {
        snprintf(out, size, "%ld min", minutes);
    }
}


void pages_icon_bars(int x, int y) {
    for (size_t r = 0; r < sizeof(pages_bars) / sizeof(pages_bars[0]); r += 1) {
        for (size_t c = 0; pages_bars[r][c] != '\0'; c += 1) {
            if (pages_bars[r][c] == '#') {
                frame_set(x + (int) c, y + (int) r, true);
            }
        }
    }
}


static bool pages_joined(void) {
    return pages_wifi.state == WIFI_JOINED;
}


static bool pages_not_joined(void) {
    return !pages_joined();
}


// --- The values ---------------------------------------------------------------------------------------------------

static void pages_network(char *out, size_t room) {
    snprintf(out, room, "%s", pages_wifi.network);
}


static void pages_network_or_none(char *out, size_t room) {
    snprintf(out, room, "%s", pages_wifi.network[0] != '\0' ? pages_wifi.network : "-");
}


static void pages_address(char *out, size_t room) {
    snprintf(out, room, "%s", pages_wifi.address);
}


static void pages_host(char *out, size_t room) {
    snprintf(out, room, "%s", pages_wifi.host);
}


static void pages_signal_words(char *out, size_t room) {
    snprintf(out, room, "%d dBm", pages_signal);
}


// The Wi-Fi card's words for a state that is not joined (menu_12864.py's NOT_JOINED)
static void pages_not_joined_words(char *out, size_t room) {
    static const char *const words[][2] = {
        {"starting", "starting"}, {"connecting", "joining"}, {"lost", "joining again"}, {"setup", "setting up"},
        {"setup_failed", "setting up"},
    };
    const char *state = wifi_state_name(pages_wifi.state);
    for (size_t idx = 0; idx < sizeof(words) / sizeof(words[0]); idx += 1) {
        if (strcmp(state, words[idx][0]) == 0) {
            state = words[idx][1];
            break;
        }
    }
    snprintf(out, room, "%s", state);
}


static void pages_idle_words(char *out, size_t room) {
    int idx = pages_idle_index(pages_ui->idle_after());
    snprintf(out, room, "%s", idx >= 0 ? pages_idle_choices[idx].words : "?");
}


static int pages_idle_count(void) {
    return PAGES_IDLE_CHOICES;
}


static const char *pages_idle_option(int idx) {
    return pages_idle_choices[idx].words;
}


static int pages_idle_current(void) {
    return pages_idle_index(pages_ui->idle_after());
}


static void pages_idle_choose(int idx) {
    pages_ui->choose_idle_after(pages_idle_seconds(idx));
}


static void pages_version(char *out, size_t room) {
    snprintf(out, room, "%s", esp_app_get_description()->version);
}


static void pages_unit(char *out, size_t room) {
    char unit[8] = "";
    sscanf(pages_wifi.host, "om-%7[^.]", unit);
    snprintf(out, room, "%s", unit);
}


static void pages_kept(char *out, size_t room) {
    snprintf(out, room, "%u of %u", (unsigned) message_store_count(), (unsigned) MESSAGE_SLOTS);
}


static void pages_up(char *out, size_t room) {
    pages_uptime_words(esp_timer_get_time() / 1000000, out, room);
}


static void pages_leaves(char *out, size_t room) {
    if (pages_wifi.network[0] != '\0') {
        snprintf(out, room, "Leaves %s and", pages_wifi.network);
    }
    else {
        snprintf(out, room, "Forgets the network");
    }
}


static void pages_setup_name(char *out, size_t room) {
    snprintf(out, room, "%s", pages_wifi.setup_name);
}


static void pages_app(char *out, size_t room) {
    snprintf(out, room, "SoftAP Prov");
}


static void pages_pop(char *out, size_t room) {
    snprintf(out, room, "%s", pages_wifi.pop);
}


// The payload as Espressif's examples print it for the ESP provisioning apps
static void pages_setup_code(char *out, size_t room) {
    snprintf(out, room, "{\"ver\":\"v1\",\"name\":\"%s\",\"pop\":\"%s\",\"transport\":\"softap\"}",
             pages_wifi.setup_name, pages_wifi.pop);
}


static bool pages_code_fits(void) {
    char code[MENU_CODE_TEXT];
    pages_setup_code(code, sizeof(code));
    return menu_view_code_fits(code);
}


static bool pages_code_lacking(void) {
    return !pages_code_fits();
}


static void pages_setup_title(char *out, size_t room) {
    snprintf(out, room, "%s", pages_wifi.state == WIFI_SETUP_FAILED ? "Set up Wi-Fi: failed" : "Set up Wi-Fi");
}


static void pages_ask_setup(void) {
    // The set-up's page follows when the service starts waiting for the app
    wifi_request_setup();
    menu_nav_back();
}


static void pages_open_display(void) {
    pages_ui->open_display();
}


// Doom (ADR-004): the row says when the second slot holds none
static void pages_doom_value(char *out, size_t room) {
    snprintf(out, room, "%s", doom_slot_installed() ? "" : "not installed");
}


static void pages_no(char *out, size_t room) {
    snprintf(out, room, "no");
}


static void pages_writes_it(char *out, size_t room) {
    snprintf(out, room, "writes it");
}


// Play: a restart into Doom; it returns only when it cannot, and the dialog closes
static void pages_play_doom(void) {
    doom_slot_start();
    menu_nav_back();
}


// --- The pages ----------------------------------------------------------------------------------------------------

static const menu_row_t pages_confirm_rows[] = {
    {.label = "", .kind = MENU_ROW_INFO, .value = pages_leaves},
    {.label = "waits for the app", .kind = MENU_ROW_INFO},
    {.label = "Set up", .kind = MENU_ROW_ACTION, .act = pages_ask_setup},
};
static const menu_page_t pages_confirm = {
    .kind = MENU_PAGE_DIALOG, .id = "confirm", .title = "Set up again?",
    .rows = pages_confirm_rows, .row_count = sizeof(pages_confirm_rows) / sizeof(pages_confirm_rows[0]),
};


static void pages_open_confirm(void) {
    menu_nav_push(&pages_confirm);
}


// Doom (ADR-004), asked first: the pager is offline while Doom runs. Opens on Cancel
static const menu_row_t pages_doom_rows[] = {
    {.label = "The pager is offline", .kind = MENU_ROW_INFO},
    {.label = "until Doom quits", .kind = MENU_ROW_INFO},
    {.label = "Play", .kind = MENU_ROW_ACTION, .act = pages_play_doom},
};
static const menu_page_t pages_doom = {
    .kind = MENU_PAGE_DIALOG, .id = "doom", .title = "Play Doom?",
    .rows = pages_doom_rows, .row_count = sizeof(pages_doom_rows) / sizeof(pages_doom_rows[0]),
};

// Doom's card on a unit without it: what it lacks, and what writes it
static const menu_row_t pages_no_doom_rows[] = {
    {.label = "Installed", .kind = MENU_ROW_INFO, .value = pages_no},
    {.label = "flash_doom.ps1", .kind = MENU_ROW_INFO, .value = pages_writes_it},
};
static const menu_page_t pages_no_doom = {
    .kind = MENU_PAGE_NOTES, .id = "nodoom", .title = "Doom",
    .rows = pages_no_doom_rows, .row_count = sizeof(pages_no_doom_rows) / sizeof(pages_no_doom_rows[0]),
};


static void pages_open_doom(void) {
    menu_nav_push(doom_slot_installed() ? &pages_doom : &pages_no_doom);
}


static const menu_row_t pages_wifi_rows[] = {
    {.label = "Joined", .kind = MENU_ROW_INFO, .value = pages_network, .shown = pages_joined},
    {.label = "IP", .kind = MENU_ROW_INFO, .value = pages_address, .shown = pages_joined},
    {.label = "Not joined", .kind = MENU_ROW_INFO, .value = pages_not_joined_words, .shown = pages_not_joined},
    {.label = "Network", .kind = MENU_ROW_INFO, .value = pages_network_or_none, .shown = pages_not_joined},
    {.label = "Name", .kind = MENU_ROW_INFO, .value = pages_host},
    {.label = "Signal", .kind = MENU_ROW_INFO, .value = pages_signal_words, .shown = pages_joined},
    {.label = "Set up again", .kind = MENU_ROW_ACTION, .act = pages_open_confirm},
};
static const menu_page_t pages_wifi_card = {
    .kind = MENU_PAGE_NOTES, .id = "wifi", .title = "Wi-Fi",
    .rows = pages_wifi_rows, .row_count = sizeof(pages_wifi_rows) / sizeof(pages_wifi_rows[0]),
};

static const menu_row_t pages_about_rows[] = {
    {.label = "Firmware", .kind = MENU_ROW_INFO, .value = pages_version},
    {.label = "Unit", .kind = MENU_ROW_INFO, .value = pages_unit},
    {.label = "Messages", .kind = MENU_ROW_INFO, .value = pages_kept},
    {.label = "Up", .kind = MENU_ROW_INFO, .value = pages_up},
};
static const menu_page_t pages_about = {
    .kind = MENU_PAGE_NOTES, .id = "about", .title = "About",
    .rows = pages_about_rows, .row_count = sizeof(pages_about_rows) / sizeof(pages_about_rows[0]),
};

// The menu's Wi-Fi: the set-up while the unit waits for the app, else its card
static void pages_open_wifi(void) {
    if (pages_wifi.state == WIFI_SETUP || pages_wifi.state == WIFI_SETUP_FAILED) {
        pages_ui->open_setup();
        return;
    }
    menu_nav_push(&pages_wifi_card);
}


static const menu_row_t pages_menu_rows[] = {
    {.label = "Wi-Fi", .kind = MENU_ROW_ACTION, .act = pages_open_wifi, .opens = true, .value = pages_network},
    {.label = "Idle after", .kind = MENU_ROW_CHOICE, .value = pages_idle_words, .count = pages_idle_count,
     .option = pages_idle_option, .current = pages_idle_current, .choose = pages_idle_choose},
    {.label = "Display", .kind = MENU_ROW_ACTION, .act = pages_open_display, .opens = true},
    {.label = "Doom", .kind = MENU_ROW_ACTION, .act = pages_open_doom, .opens = true, .value = pages_doom_value},
    {.label = "About", .kind = MENU_ROW_PAGE, .page = &pages_about},
};
static const menu_page_t pages_menu = {
    .kind = MENU_PAGE_LIST, .id = "menu", .title = "Menu",
    .rows = pages_menu_rows, .row_count = sizeof(pages_menu_rows) / sizeof(pages_menu_rows[0]),
};

static const menu_row_t pages_setup_rows[] = {
    {.label = "Join", .kind = MENU_ROW_INFO, .value = pages_setup_name, .bold = true},
    {.label = "App", .kind = MENU_ROW_INFO, .value = pages_app},
    {.label = "PoP", .kind = MENU_ROW_INFO, .value = pages_pop, .bold = true},
    {.label = "or scan the code", .kind = MENU_ROW_INFO, .shown = pages_code_fits},
    {.label = "in the ESP SoftAP Prov app", .kind = MENU_ROW_INFO, .shown = pages_code_lacking},
};
static const menu_page_t pages_setup = {
    .kind = MENU_PAGE_CODE, .id = "setup", .title_now = pages_setup_title,
    .rows = pages_setup_rows, .row_count = sizeof(pages_setup_rows) / sizeof(pages_setup_rows[0]),
    .code = pages_setup_code,
};


// --- The calls ----------------------------------------------------------------------------------------------------

esp_err_t pages_init(const pages_ui_t *ui) {
    pages_ui = ui;
    bool fits = menu_view_init(frame_lvgl_screen(), frame_lv_font(&font_menu, false),
                               frame_lv_font(&font_menu_bold, false));
    ESP_RETURN_ON_FALSE(fits, ESP_ERR_INVALID_STATE, TAG, "the menu's faces do not fit its grid");
    menu_nav_set_shown(menu_view_list_rows(), menu_view_notes_lines());
    return ESP_OK;
}


void pages_open_menu(void) {
    pages_setup_only = false;
    menu_nav_set_root_back(true);
    menu_nav_open(&pages_menu);
}


void pages_open_setup(void) {
    pages_setup_only = true;
    menu_nav_set_root_back(false);
    menu_nav_open(&pages_setup);
}


bool pages_is_open(void) {
    return menu_nav_is_open();
}


bool pages_in_setup(void) {
    return pages_setup_only && menu_nav_is_open();
}


bool pages_key(knob_event_t event) {
    static const menu_key_t keys[] = {
        [KNOB_CW] = MENU_KEY_NEXT, [KNOB_CCW] = MENU_KEY_PREV, [KNOB_CLICK] = MENU_KEY_ENTER,
        [KNOB_BACK] = MENU_KEY_BACK,
    };
    wifi_get_status(&pages_wifi);
    return menu_nav_key(keys[event]);
}


// A focus in words: "title", or the row's number
static const char *pages_focus_word(int focus, char *out, size_t size) {
    if (focus < 0) {
        return "title";
    }
    snprintf(out, size, "%d", focus);
    return out;
}


void pages_draw(void) {
    wifi_get_status(&pages_wifi);
    pages_signal = wifi_signal();
    menu_screen_t screen;
    menu_nav_screen(&screen);
    screen.mark = pages_joined();
    frame_clear();
    menu_view_draw(&screen);

    int joined = pages_joined() ? 1 : 0;
    char what[FRAME_WHAT_MAX];
    char focus[8];
    const char *focus_word = pages_focus_word(screen.focus, focus, sizeof(focus));
    if (screen.choice) {
        snprintf(what, sizeof(what), "idle focus=%s first=%d now=%lu joined=%d", focus_word, screen.first,
                 (unsigned long) pages_ui->idle_after(), joined);
    }
    else if (strcmp(screen.id, "menu") == 0) {
        snprintf(what, sizeof(what), "menu focus=%s first=%d idle=%lu doom=%d joined=%d", focus_word, screen.first,
                 (unsigned long) pages_ui->idle_after(), doom_slot_installed() ? 1 : 0, joined);
    }
    else if (strcmp(screen.id, "wifi") == 0) {
        const char *card = screen.focus < 0 ? "title" : (screen.button_reached ? "button" : "top");
        snprintf(what, sizeof(what), "wifi focus=%s state=%s signal=%d joined=%d", card,
                 wifi_state_name(pages_wifi.state), pages_signal, joined);
    }
    else if (strcmp(screen.id, "doom") == 0) {
        snprintf(what, sizeof(what), "doom play=%d joined=%d", screen.softkey_focus == 1 ? 1 : 0, joined);
    }
    else if (strcmp(screen.id, "nodoom") == 0) {
        snprintf(what, sizeof(what), "nodoom focus=%s joined=%d", screen.focus < 0 ? "title" : "top", joined);
    }
    else if (strcmp(screen.id, "confirm") == 0) {
        snprintf(what, sizeof(what), "confirm setup=%d joined=%d", screen.softkey_focus == 1 ? 1 : 0, joined);
    }
    else if (strcmp(screen.id, "about") == 0) {
        char up[24];
        pages_up(up, sizeof(up));
        for (char *c = up; *c != '\0'; c += 1) {
            *c = *c == ' ' ? '_' : *c;
        }
        snprintf(what, sizeof(what), "about focus=%s v=%s up=%s joined=%d", screen.focus < 0 ? "title" : "top",
                 esp_app_get_description()->version, up, joined);
    }
    else {
        snprintf(what, sizeof(what), "setup failed=%d qr=%d", pages_wifi.state == WIFI_SETUP_FAILED ? 1 : 0,
                 menu_view_code_drawn() ? 1 : 0);
    }
    frame_flush(what);
}
