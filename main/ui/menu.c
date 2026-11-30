#include <stdio.h>
#include <string.h>

#include "display.h"
#include "font.h"
#include "frame.h"
#include "menu.h"
#include "qrcode.h"
#include "text.h"

// The grid (menu_12864.py, after OpenTrickler's)
#define TITLE_BASE 9
#define RULE_Y 11
#define CONTENT_TOP 13
#define ROW_H 13
#define SOFTKEY_TOP 53
#define CODES_MAX 64

// What follows from the faces' heights (use_faces in OpenTrickler's mock)
static int menu_row_base;
static int menu_dense_h;
static int menu_dense_base;
static int menu_dense_shown;
static int menu_softkey_base;

// OpenTrickler's title mark while joined, and a choice's check
static const char *const menu_bars[] = {"         ##", "         ##", "      ## ##", "      ## ##", "   ## ## ##",
                                        "   ## ## ##", "## ## ## ##", "## ## ## ##"};
static const char *const menu_check[] = {"      #", "     ##", "#   ## ", "## ##  ", " ###   ", "  #    "};

static const struct {
    uint32_t seconds;
    const char *words;
} menu_idle_choices[MENU_IDLE_CHOICES] = {
    {30, "30 s"}, {60, "1 min"}, {300, "5 min"}, {900, "15 min"}, {3600, "1 hour"}, {0, "Never"},
};

// A card's line: a key and its value, or the button (key NULL)
typedef struct {
    const char *key;
    const char *value;
} menu_pair_t;


// The cap and the descent as panel.py's Font takes them: the cap from "H" and "0", the descent from the printable
// ASCII the face itself has (not its fallback's)
static void menu_metrics(const font_t *face, int *cap, int *descent) {
    font_t own = *face;
    own.fallback = NULL;
    font_glyph_t glyph;
    *cap = 0;
    *descent = 0;
    const uint32_t caps[] = {'H', '0'};
    for (size_t idx = 0; idx < 2; idx += 1) {
        if (font_glyph(&own, caps[idx], &glyph) && glyph.h + glyph.yoff > *cap) {
            *cap = glyph.h + glyph.yoff;
        }
    }
    for (uint32_t code = 32; code < 127; code += 1) {
        if (font_glyph(&own, code, &glyph) && -glyph.yoff > *descent) {
            *descent = -glyph.yoff;
        }
    }
}


esp_err_t menu_init(void) {
    int cap;
    int descent;
    menu_metrics(&font_menu, &cap, &descent);
    int height = cap + descent;
    menu_row_base = (ROW_H - 1 - height) / 2 + cap;
    menu_dense_h = height + 1;
    menu_dense_base = cap;
    menu_dense_shown = (DISPLAY_HEIGHT - CONTENT_TOP) / menu_dense_h;
    menu_softkey_base = SOFTKEY_TOP + (DISPLAY_HEIGHT - SOFTKEY_TOP - height) / 2 + cap;
    return height > 0 && height < ROW_H ? ESP_OK : ESP_ERR_INVALID_STATE;
}


uint32_t menu_idle_seconds(int index) {
    return index >= 0 && index < MENU_IDLE_CHOICES ? menu_idle_choices[index].seconds : 0;
}


int menu_idle_index(uint32_t seconds) {
    for (int idx = 0; idx < MENU_IDLE_CHOICES; idx += 1) {
        if (menu_idle_choices[idx].seconds == seconds) {
            return idx;
        }
    }
    return -1;
}


static const char *menu_idle_words(uint32_t seconds) {
    int idx = menu_idle_index(seconds);
    return idx >= 0 ? menu_idle_choices[idx].words : "?";
}


static void menu_icon(int x, int y, const char *const *art, size_t rows, bool lit) {
    for (size_t r = 0; r < rows; r += 1) {
        for (size_t c = 0; art[r][c] != '\0'; c += 1) {
            if (art[r][c] == '#') {
                frame_set(x + (int) c, y + (int) r, lit);
            }
        }
    }
}


void menu_icon_bars(int x, int y) {
    menu_icon(x, y, menu_bars, sizeof(menu_bars) / sizeof(menu_bars[0]), true);
}


static int menu_width(const font_t *font, const char *utf8) {
    uint32_t codes[CODES_MAX];
    size_t n = text_decode(utf8, strlen(utf8), codes, CODES_MAX);
    return text_width(font, codes, n, false);
}


// UTF-8 clipped to `width` with an ellipsis (pager_12864.py's clipped), its right edge at `right`
static void menu_right(const font_t *font, int right, int base, const char *utf8, int width, bool lit) {
    uint32_t codes[CODES_MAX];
    size_t n = text_decode(utf8, strlen(utf8), codes, CODES_MAX);
    int w = text_clipped_width(font, codes, n, width, false);
    text_draw_clipped(font, right - w, base, codes, n, width, lit, false);
}


// UTF-8 clipped to `width`, centred on the panel
static void menu_centre(const font_t *font, int base, const char *utf8, int width, bool lit) {
    uint32_t codes[CODES_MAX];
    size_t n = text_decode(utf8, strlen(utf8), codes, CODES_MAX);
    int w = text_clipped_width(font, codes, n, width, false);
    text_draw_clipped(font, (DISPLAY_WIDTH - w) / 2, base, codes, n, width, lit, false);
}


// The title band: "< " when Back leads up, in reverse when focused, the Wi-Fi mark when joined, the rule
static void menu_title(const char *text, bool back, bool joined, bool focused) {
    char words[48];
    snprintf(words, sizeof(words), "%s%s", back ? "< " : "", text);
    if (focused) {
        frame_rect(0, 0, menu_width(&font_menu_bold, words) + 3, RULE_Y - 1, true);
    }
    text_draw_utf8(&font_menu_bold, 1, TITLE_BASE, words, !focused, false);
    if (joined) {
        menu_icon_bars(DISPLAY_WIDTH - 11, 1);
    }
    frame_rect(0, RULE_Y, DISPLAY_WIDTH, 1, true);
}


static void menu_scrollbar(int first, int shown, int total) {
    if (total <= shown) {
        return;
    }
    int span = DISPLAY_HEIGHT - CONTENT_TOP;
    int length = span * shown / total;
    length = length > 4 ? length : 4;
    int rest = total - shown > 1 ? total - shown : 1;
    int at = CONTENT_TOP + (span - length) * first / rest;
    frame_rect(DISPLAY_WIDTH - 1, CONTENT_TOP, 1, span, true);
    frame_rect(DISPLAY_WIDTH - 3, at, 3, length, true);
}


void menu_draw_menu(int focus, const char *network, uint32_t idle_after_s, bool joined) {
    frame_clear();
    menu_title("Menu", true, joined, focus == MENU_TITLE);
    const char *labels[MENU_ROWS] = {"Wi-Fi", "Idle after", "Display", "About"};
    const char *values[MENU_ROWS] = {network, menu_idle_words(idle_after_s), "", ""};
    int edge = DISPLAY_WIDTH - 3;
    for (int idx = 0; idx < MENU_ROWS; idx += 1) {
        int top = CONTENT_TOP + idx * ROW_H;
        int base = top + menu_row_base;
        bool lit = idx != focus;
        if (!lit) {
            frame_rect(0, top, edge + 2, ROW_H - 1, true);
        }
        int label_w = text_draw_utf8(&font_menu, 3, base, labels[idx], lit, false);
        int right = edge;
        menu_right(&font_menu, right, base, ">", DISPLAY_WIDTH, lit);
        right -= menu_width(&font_menu, ">") + 3;
        if (values[idx][0] != '\0') {
            menu_right(&font_menu, right, base, values[idx], right - (3 + label_w + 6), lit);
        }
    }
}


void menu_draw_idle(uint32_t now_s, int focus, int first, bool joined) {
    frame_clear();
    menu_title("Idle after", true, joined, focus == MENU_TITLE);
    int now = menu_idle_index(now_s);
    int edge = MENU_IDLE_CHOICES > MENU_LIST_ROWS ? DISPLAY_WIDTH - 5 : DISPLAY_WIDTH - 3;
    for (int idx = 0; idx < MENU_LIST_ROWS && first + idx < MENU_IDLE_CHOICES; idx += 1) {
        int top = CONTENT_TOP + idx * ROW_H;
        bool reverse = first + idx == focus;
        if (reverse) {
            frame_rect(0, top, edge + 2, ROW_H - 1, true);
        }
        text_draw_utf8(&font_menu, 3, top + menu_row_base, menu_idle_choices[first + idx].words, !reverse, false);
        if (first + idx == now) {
            menu_icon(edge - 7, top + 3, menu_check, sizeof(menu_check) / sizeof(menu_check[0]), !reverse);
        }
    }
    menu_scrollbar(first, MENU_LIST_ROWS, MENU_IDLE_CHOICES);
}


// A card (menu_12864.py's dense): its pairs a line each, the button (when `button` is not NULL) at its end, shown
// from its top or, when the button is focused, from its end
static void menu_dense(const menu_pair_t *pairs, int count, const char *button, bool button_focused) {
    int width = DISPLAY_WIDTH - 3 - 5;
    int total = count + (button != NULL ? 1 : 0);
    int first = 0;
    if (button_focused && total > menu_dense_shown) {
        first = total - menu_dense_shown;
    }
    for (int idx = 0; idx < menu_dense_shown && first + idx < total; idx += 1) {
        int y = CONTENT_TOP + idx * menu_dense_h;
        int base = y + menu_dense_base;
        int item = first + idx;
        if (item == count) {
            if (button_focused) {
                frame_rect(2, y, DISPLAY_WIDTH - 8, menu_dense_h, true);
            }
            else {
                frame_outline(2, y, DISPLAY_WIDTH - 8, menu_dense_h);
            }
            menu_centre(&font_menu, base, button, DISPLAY_WIDTH * 4, !button_focused);
            continue;
        }
        int key_w = text_draw_utf8(&font_menu, 3, base, pairs[item].key, true, false);
        menu_right(&font_menu, 3 + width, base, pairs[item].value, width - key_w - 6, true);
    }
    menu_scrollbar(first, menu_dense_shown, total);
}


// The Wi-Fi card's words for a state that is not joined (menu_12864.py's NOT_JOINED)
static const char *menu_not_joined(const char *state) {
    static const char *const words[][2] = {
        {"starting", "starting"}, {"connecting", "joining"}, {"lost", "joining again"}, {"setup", "setting up"},
        {"setup_failed", "setting up"},
    };
    for (size_t idx = 0; idx < sizeof(words) / sizeof(words[0]); idx += 1) {
        if (strcmp(state, words[idx][0]) == 0) {
            return words[idx][1];
        }
    }
    return state;
}


void menu_draw_wifi(const char *state, const char *network, const char *address, const char *host, int signal,
                    menu_card_focus_t focus, bool joined) {
    frame_clear();
    menu_title("Wi-Fi", true, joined, focus == MENU_CARD_TITLE);
    char dbm[16];
    snprintf(dbm, sizeof(dbm), "%d dBm", signal);
    if (strcmp(state, "joined") == 0) {
        menu_pair_t pairs[] = {{"Joined", network}, {"IP", address}, {"Name", host}, {"Signal", dbm}};
        menu_dense(pairs, 4, "Set up again", focus == MENU_CARD_BUTTON);
    }
    else {
        menu_pair_t pairs[] = {{"Not joined", menu_not_joined(state)}, {"Network", network[0] ? network : "-"},
                               {"Name", host}};
        menu_dense(pairs, 3, "Set up again", focus == MENU_CARD_BUTTON);
    }
}


static void menu_softkey(const char *text, bool at_left, bool focused) {
    int width = menu_width(&font_menu, text) + 6;
    int x = at_left ? 0 : DISPLAY_WIDTH - width;
    if (focused) {
        frame_rect(x, SOFTKEY_TOP, width, DISPLAY_HEIGHT - SOFTKEY_TOP, true);
    }
    text_draw_utf8(&font_menu, x + 3, menu_softkey_base, text, !focused, false);
}


void menu_draw_confirm(const char *network, bool focus_setup, bool joined) {
    frame_clear();
    menu_title("Set up again?", false, joined, false);
    char leaves[64] = "Forgets the network";
    if (network[0] != '\0') {
        snprintf(leaves, sizeof(leaves), "Leaves %s and", network);
    }
    menu_centre(&font_menu, 29, leaves, DISPLAY_WIDTH - 4, true);
    menu_centre(&font_menu, 40, "waits for the app", DISPLAY_WIDTH * 4, true);
    menu_softkey("Cancel", true, !focus_setup);
    menu_softkey("Set up", false, focus_setup);
}


void menu_draw_about(const char *version, const char *unit, size_t kept, size_t slots, const char *up,
                     menu_card_focus_t focus, bool joined) {
    frame_clear();
    menu_title("About", true, joined, focus == MENU_CARD_TITLE);
    char messages[24];
    snprintf(messages, sizeof(messages), "%u of %u", (unsigned) kept, (unsigned) slots);
    menu_pair_t pairs[] = {{"Firmware", version}, {"Unit", unit}, {"Messages", messages}, {"Up", up}};
    menu_dense(pairs, 4, NULL, false);
}


void menu_uptime_words(int64_t seconds, char *out, size_t size) {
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


// The QR code's place (pager_12864.py's QR_X, QR_Y + 1): one pixel a module, four modules of lit glass around it
#define MENU_QR_X 4
#define MENU_QR_Y 17
#define MENU_QR_TEXT_X 42
#define MENU_QR_VERSION_MAX 4           // 33 x 33: the set-up's 69 bytes at the lowest correction
static bool menu_qr_drawn;


static void menu_qr_draw(esp_qrcode_handle_t code) {
    int size = esp_qrcode_get_size(code);
    for (int y = 0; y < size; y += 1) {
        for (int x = 0; x < size; x += 1) {
            if (esp_qrcode_get_module(code, x, y)) {
                frame_set(MENU_QR_X + x, MENU_QR_Y + y, true);
            }
        }
    }
    menu_qr_drawn = true;
}


bool menu_draw_setup(const char *setup_name, const char *pop, bool failed) {
    frame_clear();
    const char *title = failed ? "Set up Wi-Fi: failed" : "Set up Wi-Fi";
    menu_title(title, false, false, false);

    // The payload as Espressif's examples print it for the ESP provisioning apps
    char payload[128];
    snprintf(payload, sizeof(payload), "{\"ver\":\"v1\",\"name\":\"%s\",\"pop\":\"%s\",\"transport\":\"softap\"}",
             setup_name, pop);
    esp_qrcode_config_t config = {
        .display_func = menu_qr_draw,
        .max_qrcode_version = MENU_QR_VERSION_MAX,
        .qrcode_ecc_level = ESP_QRCODE_ECC_LOW,
    };
    menu_qr_drawn = false;
    bool qr = esp_qrcode_generate(&config, payload) == ESP_OK && menu_qr_drawn;
    if (!qr) {
        frame_clear();
        menu_title(title, false, false, false);
    }
    int left = qr ? MENU_QR_TEXT_X : 3;
    const char *keys[4] = {"Join", "App", "PoP", qr ? "or scan the code" : "in the ESP SoftAP Prov app"};
    const char *values[3] = {setup_name, "SoftAP Prov", pop};
    for (int idx = 0; idx < 4; idx += 1) {
        int base = CONTENT_TOP + idx * menu_dense_h + menu_dense_base + 2;
        text_draw_utf8(&font_menu, left, base, keys[idx], true, false);
        if (idx < 3) {
            const font_t *font = idx == 1 ? &font_menu : &font_menu_bold;
            menu_right(font, DISPLAY_WIDTH - 2, base, values[idx], DISPLAY_WIDTH * 4, true);
        }
    }
    return qr;
}
