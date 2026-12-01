#ifndef DOOM_PORT_H_
#define DOOM_PORT_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/*
 * The layer under PrBoom (ADR-004): its I_ functions (i_system.c, i_video.c, i_main.c), the WAD mapped from flash,
 * and what the console asks of the game. The game runs in one task; the console's requests wait in queues for its
 * next tic, so nothing of the engine is touched from another task.
 */

// What the console may ask the game to do at its next tic
typedef enum {
    DOOM_ASK_WARP,          // a = episode, b = map: a new game there, at Hurt Me Plenty
    DOOM_ASK_TIMEDEMO,      // a = demo 1 to 3: played as fast as it can, its frame rate reported (@timedemo)
    DOOM_ASK_SAVE,          // a = slot 0 to 7: the game saved there by PrBoom's own save, as its menu does
    DOOM_ASK_LOAD,          // a = slot 0 to 7: the game saved there loaded
    DOOM_ASK_QUIT,          // back to the pager
    DOOM_ASK_CRASH,         // a deliberate fault, to prove a crash comes back to the pager
    DOOM_ASK_FLASH,         // a = 0 damage, 1 a pick-up, 2 the radiation suit; b = its count in tics: the player's
                            // flash set as if it happened, nothing else changed (ADR-006's tints)
} doom_ask_kind_t;

typedef struct {
    doom_ask_kind_t kind;
    int a;
    int b;
} doom_ask_t;

typedef struct {
    uint32_t frames;            // frames drawn and presented
    uint32_t fps_x10;           // over the last second's frames, times 10
    uint32_t engine_us;         // the engine between two frames: its tics, its drawing, and its wait for the next tic
    uint32_t convert_us;        // the last frame's 256 x 128 to 128 x 64 grey
    uint32_t present_us;        // the last frame's present to the driver
    uint32_t gametic;
    int episode;
    int map;
    int gamestate;              // PrBoom's gamestate_t: 0 level, 1 intermission, 2 finale, 3 demo screen
    bool menu;                  // Doom's menu is open
    bool demo;                  // a demo plays
    int palette;                // Doom's palette: 0 normal, 1 to 8 damage, 9 to 12 a pick-up, 13 the radiation suit
    uint32_t backlight;         // the backlight's colour, 0xRRGGBB
    uint32_t keys_dropped;      // key changes lost to a full queue
    uint32_t zone_needed;       // PrBoom's zone held for the game now: everything but the purgeable cache
    uint32_t zone_needed_peak;  // its most since the start: what the game has needed
    uint32_t zone_cache;        // the zone's purgeable cache now (it grows into whatever PSRAM is free)
    uint32_t heap_internal_free;
    uint32_t heap_internal_least;
    uint32_t heap_psram_free;
    uint32_t heap_psram_least;
} doom_stats_t;

/**
 * Map the WAD's partition and check it holds an IWAD; make the queues and the frame Doom draws into. Before
 * doom_port_run().
 *
 * @return ESP_ERR_NOT_FOUND when the partition holds no IWAD (scripts\flash_doom.ps1 -Wad writes one).
 */
esp_err_t doom_port_init(void);

/**
 * PrBoom's main: never returns. Leaving Doom restarts the unit, into the pager.
 */
void doom_port_run(void);

/**
 * A key pressed or released, by Doom's own code (d_event.h's KEYD_ and ASCII), for the game's next tic.
 *
 * @return false when the queue was full and the change was dropped.
 */
bool doom_port_key(bool down, int code);

/**
 * A request for the game's next tic.
 *
 * @return false when one is already waiting.
 */
bool doom_port_ask(const doom_ask_t *ask);

void doom_port_stats(doom_stats_t *stats);

/**
 * Leave Doom: the log's last lines out, then a restart. The pager is the next boot.
 */
void doom_port_leave(int code);

#endif  // DOOM_PORT_H_
