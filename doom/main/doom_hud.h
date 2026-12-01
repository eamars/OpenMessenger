#ifndef DOOM_HUD_H_
#define DOOM_HUD_H_

#include <stdbool.h>
#include <stdint.h>

#include "doom_menu.h"

/*
 * Doom's HUD on the mini 12864 (ADR-004), a port of tools/ui_mock/doom_12864.py: in the bottom 10 rows, where Doom's
 * status bar would be 4-pixel digits, the held weapon's ammo, the health, the armour and the key cards; Doom's
 * message in a band at the top. Drawn on the 128 x 64 grey after the downscale, during a level only; Doom's menu,
 * when it is up, in its place (doom_menu.h).
 */

#define DOOM_HUD_MESSAGE_MAX 80

// What the HUD showed on the frame last presented, for the console's snap (rc_run.py compares it with the mock)
typedef struct {
    bool shown;             // the band was drawn (a level, its status bar on)
    int ammo;               // -1 for a weapon without ammo
    int health;
    int armour;
    char keys[4];           // the cards held, of "BYR"
    char message[DOOM_HUD_MESSAGE_MAX];   // "" for none
    doom_menu_t menu;       // Doom's menu, drawn instead of the HUD when it is up
    int shade;              // how much the game was darkened under the HUD's and the message's text, per cent
} doom_hud_t;

/**
 * How much the game is darkened under the HUD and the message, per cent: 0 the text straight on the game, 100 a
 * black band (ADR-007, tried at the glass).
 */
void doom_hud_set_shade(int percent);

bool doom_hud_init(void);

/**
 * The HUD, or Doom's menu, drawn on a 128 x 64 framebuffer, from the game's state now. Called by the game's task, after the downscale.
 */
void doom_hud_draw(uint8_t *framebuffer);

/**
 * The frame drawn by doom_hud_draw() has been presented: its HUD is what doom_hud_get() gives from now.
 */
void doom_hud_presented(void);

/**
 * What the HUD showed on the frame last presented.
 */
void doom_hud_get(doom_hud_t *hud);

#endif  // DOOM_HUD_H_
