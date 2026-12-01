/*
    Doom's HUD (ADR-004), a port of tools/ui_mock/doom_12864.py's hud() and message(): change both together, or
    rc_run.py doom's comparison fails.
*/
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"

#include "doom_font.h"
#include "doom_hud.h"

#include "doom_engine.h"
#include "d_items.h"
#include "d_player.h"
#include "doomdef.h"
#include "doomstat.h"
#include "r_main.h"

#define W 128
#define H 64
#define BLACK 0
// The rows under the HUD, and the game's darkening under it and the message, per cent (ADR-007)
#define BAND_TOP (H - 10)
#define DOOM_HUD_SHADE_DEFAULT 30
#define GLASS 255
// The HUD's band: Doom's status bar's rows, 20 of 128, are the panel's last 10
#define BASE (H - 2)
#define MESSAGE_LINES 2

// x of each field: an icon, then its number right-aligned to the field's end
#define AMMO_X 2
#define AMMO_END 26
#define HEALTH_X 31
#define HEALTH_END 67
#define ARMOUR_X 71
#define ARMOUR_END 105
#define CARDS_X 108

// Icons, '#' the glass: a round, a cross, a shield, each 8 rows standing on the baseline
static const char *const doom_hud_ammo_icon[] = {".#.", "###", "###", "###", "###", "###", "...", "###"};
static const char *const doom_hud_health_icon[] = {"..###..", "..###..", "#######", "#######", "#######", "..###..",
                                                   "..###..", "......."};
static const char *const doom_hud_armour_icon[] = {"######", "######", "######", "######", ".####.", ".####.",
                                                   "..##..", "......"};
// A key card's letter, 3 x 5, cut out of its 5 x 8 card
static const char *const doom_hud_card_letters[3][5] = {
    {"##.", "#.#", "##.", "#.#", "##."},    // B
    {"#.#", "#.#", ".#.", ".#.", ".#."},    // Y
    {"##.", "#.#", "##.", "#.#", "#.#"},    // R
};
static const char doom_hud_card_names[] = "BYR";

static portMUX_TYPE doom_hud_lock = portMUX_INITIALIZER_UNLOCKED;
static doom_hud_t doom_hud_last;       // the frame last presented
static doom_hud_t doom_hud_pending;    // the frame drawn, not yet presented
static char doom_hud_message[DOOM_HUD_MESSAGE_MAX];


bool doom_hud_init(void) {
    return doom_font_init();
}


// From hu_stuff.c: Doom's message while Doom shows it, NULL when it stops
void I_HudMessage(const char *text) {
    if (text == NULL) {
        doom_hud_message[0] = '\0';
    }
    else {
        // A line break of Doom's is a space here: the band is a line or two, cut with "..." past that
        snprintf(doom_hud_message, sizeof(doom_hud_message), "%s", text);
        for (char *c = doom_hud_message; *c != '\0'; c++) {
            if (*c == '\n') {
                *c = ' ';
            }
        }
    }
}


static void doom_hud_set(uint8_t *fb, int x, int y, uint8_t grey) {
    if (x >= 0 && x < W && y >= 0 && y < H) {
        fb[y * W + x] = grey;
    }
}


static void doom_hud_rect(uint8_t *fb, int x, int y, int w, int h, uint8_t grey) {
    for (int yy = y; yy < y + h; yy++) {
        for (int xx = x; xx < x + w; xx++) {
            doom_hud_set(fb, xx, yy, grey);
        }
    }
}


static volatile int doom_hud_shade = DOOM_HUD_SHADE_DEFAULT;


void doom_hud_set_shade(int percent) {
    doom_hud_shade = percent < 0 ? 0 : percent > 100 ? 100 : percent;
}


// The game under the text darkened by the shade: each grey times (100 - shade) / 100
static void doom_hud_darken(uint8_t *fb, int y, int h, int shade) {
    for (int yy = y; yy < y + h && yy < H; yy++) {
        for (int x = 0; x < W; x++) {
            fb[yy * W + x] = (uint8_t) (fb[yy * W + x] * (100 - shade) / 100);
        }
    }
}


static void doom_hud_icon(uint8_t *fb, int x, const char *const *art, int rows) {
    int top = BASE - rows + 1;
    for (int r = 0; r < rows; r++) {
        for (int c = 0; art[r][c] != '\0'; c++) {
            if (art[r][c] == '#') {
                doom_hud_set(fb, x + c, top + r, GLASS);
            }
        }
    }
}


static void doom_hud_number(uint8_t *fb, int end, const char *text) {
    int len = (int) strlen(text);
    doom_font_draw(fb, &doom_font_digits, end - doom_font_width(&doom_font_digits, text, len), BASE, text, len, GLASS);
}


static void doom_hud_card(uint8_t *fb, int x, int which) {
    doom_hud_rect(fb, x, BASE - 7, 5, 8, GLASS);
    for (int r = 0; r < 5; r++) {
        for (int c = 0; c < 3; c++) {
            if (doom_hud_card_letters[which][r][c] == '#') {
                doom_hud_set(fb, x + 1 + c, BASE - 6 + r, BLACK);
            }
        }
    }
}


// Doom's message in lines of `width` pixels at most, broken at spaces; past MESSAGE_LINES the last is cut with "..."
static int doom_hud_wrap(const char *text, int width, doom_font_line_t out[MESSAGE_LINES]) {
    doom_font_line_t lines[DOOM_HUD_MESSAGE_MAX];
    int count = doom_font_wrap(&doom_font_text, text, width, lines, DOOM_HUD_MESSAGE_MAX);
    if (count > MESSAGE_LINES) {
        doom_font_cut(&doom_font_text, &lines[MESSAGE_LINES - 1], width);
        count = MESSAGE_LINES;
    }
    memcpy(out, lines, sizeof(lines[0]) * count);
    return count;
}


static void doom_hud_draw_message(uint8_t *fb, const char *text, int shade) {
    doom_font_line_t lines[MESSAGE_LINES];
    int count = doom_hud_wrap(text, W - 4, lines);
    int line_h = doom_font_text.cap + doom_font_text.descent + 1;
    doom_hud_darken(fb, 0, line_h * count, shade);
    for (int n = 0; n < count; n++) {
        int base = n * line_h + doom_font_text.cap;
        doom_font_draw_line(fb, &doom_font_text, 2, base, &lines[n], GLASS);
    }
}


void doom_hud_draw(uint8_t *fb) {
    doom_hud_t now = {.shade = doom_hud_shade};
    // Doom's menu covers the screen: no HUD under it
    bool menu = doom_menu_draw(fb, &now.menu);
    if (!menu && gamestate == GS_LEVEL) {
        const player_t *player = &players[displayplayer];
        // Over the game's bottom rows, without a band (ADR-007): Doom's view takes the whole screen, its own status
        // bar off (screenblocks 11, m_misc.c)
        {
            ammotype_t type = weaponinfo[player->readyweapon].ammo;
            now.shown = true;
            now.ammo = type == am_noammo ? -1 : player->ammo[type];
            now.health = player->health;
            now.armour = player->armorpoints;
            int held = 0;
            for (int card = 0; card < 3; card++) {
                if (player->cards[card] || player->cards[card + 3]) {
                    now.keys[held++] = doom_hud_card_names[card];
                }
            }
            char text[16];
            doom_hud_darken(fb, BAND_TOP, H - BAND_TOP, now.shade);
            doom_hud_icon(fb, AMMO_X, doom_hud_ammo_icon, 8);
            if (now.ammo < 0) {
                doom_hud_number(fb, AMMO_END, "-");
            }
            else {
                snprintf(text, sizeof(text), "%d", now.ammo);
                doom_hud_number(fb, AMMO_END, text);
            }
            doom_hud_icon(fb, HEALTH_X, doom_hud_health_icon, 8);
            snprintf(text, sizeof(text), "%d%%", now.health);
            doom_hud_number(fb, HEALTH_END, text);
            doom_hud_icon(fb, ARMOUR_X, doom_hud_armour_icon, 8);
            snprintf(text, sizeof(text), "%d%%", now.armour);
            doom_hud_number(fb, ARMOUR_END, text);
            for (int card = 0; card < 3; card++) {
                if (player->cards[card] || player->cards[card + 3]) {
                    doom_hud_card(fb, CARDS_X + card * 6, card);
                }
            }
        }
        if (doom_hud_message[0] != '\0') {
            snprintf(now.message, sizeof(now.message), "%s", doom_hud_message);
            doom_hud_draw_message(fb, now.message, now.shade);
        }
    }
    doom_hud_pending = now;
}


void doom_hud_presented(void) {
    taskENTER_CRITICAL(&doom_hud_lock);
    doom_hud_last = doom_hud_pending;
    taskEXIT_CRITICAL(&doom_hud_lock);
}


void doom_hud_get(doom_hud_t *hud) {
    taskENTER_CRITICAL(&doom_hud_lock);
    *hud = doom_hud_last;
    taskEXIT_CRITICAL(&doom_hud_lock);
}
