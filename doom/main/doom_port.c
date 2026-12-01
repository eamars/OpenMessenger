/*
    What lies between PrBoom and the rest of Doom's firmware (ADR-004): the WAD mapped, the game's main, and the
    console's keys and requests handed to the game at its tics. The engine is touched from its own task only.
*/
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "knob.h"

#include "doom_cfg.h"
#include "doom_hud.h"
#include "doom_pad.h"
#include "doom_port.h"
#include "doom_video.h"

#include "doom_engine.h"
#include "d_event.h"
#include "d_main.h"
#include "doomdef.h"
#include "doomstat.h"
#include "g_game.h"
#include "i_main.h"
#include "i_system.h"
#include "i_video.h"
#include "lprintf.h"

#define TAG "DoomPort"

// The log's last lines get out before a restart
#define DOOM_LEAVE_DELAY_MS 100

// A key change as queued: Doom's code, and pressed or released
typedef struct {
    int16_t code;
    bool down;
} doom_key_t;

esp_err_t doom_wad_map(void);   // i_system.c

void M_ClearMenus(void);        // m_menu.c
void Z_Usage(size_t *needed, size_t *cache, size_t *needed_peak);  // z_zone.c

extern int messageToPrint;          // m_menu.c: a message is up
extern boolean messageNeedsInput;   // m_menu.c: and it asks yes or no

// The unit's own knob and Back (ADR-004), so it can start a game and come home without the PC. In Doom's menu: a turn
// moves, a click chooses (and answers yes to a question), Back is Esc. In the game: a turn turns the player, a click
// fires, Back opens the menu. A detent is a press held a moment, released at a later tic
#define DOOM_KNOB_QUEUE_LENGTH 16
#define DOOM_KNOB_MENU_MS 40
#define DOOM_KNOB_TURN_MS 90
#define DOOM_KNOB_FIRE_MS 120
#define DOOM_KNOB_HELD 4

typedef struct {
    int code;
    int64_t until_us;       // 0: free
} doom_knob_held_t;

static QueueHandle_t doom_keys;
static QueueHandle_t doom_asks;
static QueueHandle_t doom_knob;
static volatile uint32_t doom_keys_dropped;
static doom_knob_held_t doom_knob_held[DOOM_KNOB_HELD];


esp_err_t doom_port_init(void) {
    doom_keys = xQueueCreate(DOOM_KEY_QUEUE_LENGTH, sizeof(doom_key_t));
    doom_asks = xQueueCreate(1, sizeof(doom_ask_t));
    doom_knob = xQueueCreate(DOOM_KNOB_QUEUE_LENGTH, sizeof(uint32_t));
    ESP_RETURN_ON_FALSE(doom_keys != NULL && doom_asks != NULL && doom_knob != NULL, ESP_ERR_NO_MEM, TAG, "queues");
    ESP_RETURN_ON_ERROR(knob_init(doom_knob), TAG, "the knob");
    ESP_RETURN_ON_FALSE(doom_hud_init(), ESP_ERR_INVALID_STATE, TAG, "the HUD's fonts");
    return doom_wad_map();
}


// A key the knob pressed, let go once its time is up (doom_port_knob_release)
static void doom_port_knob_press(int code, int hold_ms) {
    event_t event = {.type = ev_keydown, .data1 = code};
    D_PostEvent(&event);
    for (int i = 0; i < DOOM_KNOB_HELD; i++) {
        if (doom_knob_held[i].until_us == 0 || doom_knob_held[i].code == code) {
            doom_knob_held[i] = (doom_knob_held_t) {.code = code, .until_us = esp_timer_get_time() + hold_ms * 1000};
            return;
        }
    }
    event.type = ev_keyup;          // nowhere to hold it: a tap
    D_PostEvent(&event);
}


static void doom_port_knob_release(void) {
    int64_t now = esp_timer_get_time();
    for (int i = 0; i < DOOM_KNOB_HELD; i++) {
        if (doom_knob_held[i].until_us != 0 && doom_knob_held[i].until_us <= now) {
            event_t event = {.type = ev_keyup, .data1 = doom_knob_held[i].code};
            D_PostEvent(&event);
            doom_knob_held[i].until_us = 0;
        }
    }
}


static void doom_port_knob(void) {
    doom_port_knob_release();
    uint32_t got;
    while (xQueueReceive(doom_knob, &got, 0) == pdTRUE) {
        bool menu = menuactive || messageToPrint;
        switch ((knob_event_t) got) {
        case KNOB_CW:
            doom_port_knob_press(menu ? KEYD_DOWNARROW : KEYD_RIGHTARROW, menu ? DOOM_KNOB_MENU_MS : DOOM_KNOB_TURN_MS);
            break;
        case KNOB_CCW:
            doom_port_knob_press(menu ? KEYD_UPARROW : KEYD_LEFTARROW, menu ? DOOM_KNOB_MENU_MS : DOOM_KNOB_TURN_MS);
            break;
        case KNOB_CLICK:
            if (messageToPrint && messageNeedsInput) {
                doom_port_knob_press('y', DOOM_KNOB_MENU_MS);
            }
            else {
                doom_port_knob_press(menu ? KEYD_ENTER : KEYD_RCTRL, menu ? DOOM_KNOB_MENU_MS : DOOM_KNOB_FIRE_MS);
            }
            break;
        case KNOB_BACK:
            doom_port_knob_press(KEYD_ESCAPE, DOOM_KNOB_MENU_MS);
            break;
        }
    }
}


void doom_port_run(void) {
    static const char *const args[] = {"doom", "-nosound", NULL};
    doom_main(2, args);
    doom_port_leave(0);
}


// PrBoom's zone (z_zone.c) is a cache that grows until an allocation fails, then purges. Its blocks come from PSRAM
// only, so it never takes the internal RAM the system's tasks and drivers need
void *I_ZoneAlloc(size_t size) {
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}


bool doom_port_key(bool down, int code) {
    doom_key_t key = {.code = (int16_t) code, .down = down};
    if (xQueueSend(doom_keys, &key, 0) != pdTRUE) {
        doom_keys_dropped++;
        return false;
    }
    return true;
}


bool doom_port_ask(const doom_ask_t *ask) {
    return xQueueSend(doom_asks, ask, 0) == pdTRUE;
}


void doom_port_leave(int code) {
    printf("@doom leave %d\n", code);
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(DOOM_LEAVE_DELAY_MS));
    esp_restart();
}


// A timed demo's end (g_game.c's G_CheckDemoStatus): its frame rate, then the demos go on
void I_TimedemoDone(unsigned gametics, unsigned realtics) {
    unsigned fps_x10 = realtics > 0 ? gametics * TICRATE * 10 / realtics : 0;
    printf("@timedemo gametics=%u realtics=%u fps=%u.%u\n", gametics, realtics, fps_x10 / 10, fps_x10 % 10);
    fflush(stdout);
}


static void doom_port_answer(const doom_ask_t *ask) {
    switch (ask->kind) {
    case DOOM_ASK_WARP:
        M_ClearMenus();
        G_DeferedInitNew(sk_medium, ask->a, ask->b);
        break;
    case DOOM_ASK_TIMEDEMO: {
        static char name[8];
        snprintf(name, sizeof(name), "demo%d", ask->a);
        M_ClearMenus();
        singletics = true;
        timingdemo = true;
        G_DeferedPlayDemo(name);
        break;
    }
    case DOOM_ASK_SAVE: {
        static char description[24];
        snprintf(description, sizeof(description), "slot %d", ask->a);
        G_SaveGame(ask->a, description);
        break;
    }
    case DOOM_ASK_LOAD:
        M_ClearMenus();
        G_LoadGame(ask->a, false);
        break;
    case DOOM_ASK_QUIT:
        doom_port_leave(0);
        break;
    case DOOM_ASK_FLASH: {
        player_t *player = &players[consoleplayer];
        if (ask->a == 0) {
            player->damagecount = ask->b;
        }
        else if (ask->a == 1) {
            player->bonuscount = ask->b;
        }
        else {
            player->powers[pw_ironfeet] = ask->b;
        }
        break;
    }
    case DOOM_ASK_CRASH: {
        volatile int *nowhere = NULL;
        *nowhere = 1;
        break;
    }
    }
}


// Each of the game's tics: the keys and the request waiting, as events for the engine
void I_StartTic(void) {
    doom_port_knob();
    doom_pad_tic();
    doom_key_t key;
    while (xQueueReceive(doom_keys, &key, 0) == pdTRUE) {
        event_t event = {.type = key.down ? ev_keydown : ev_keyup, .data1 = key.code};
        D_PostEvent(&event);
    }
    doom_ask_t ask;
    if (xQueueReceive(doom_asks, &ask, 0) == pdTRUE) {
        doom_port_answer(&ask);
    }
}


void doom_port_stats(doom_stats_t *stats) {
    doom_video_stats_t video;
    doom_video_stats(&video);
    size_t needed, cache, needed_peak;
    Z_Usage(&needed, &cache, &needed_peak);
    *stats = (doom_stats_t) {
        .frames = video.frames,
        .fps_x10 = video.fps_x10,
        .engine_us = video.engine_us,
        .convert_us = video.convert_us,
        .present_us = video.present_us,
        .gametic = (uint32_t) gametic,
        .episode = gameepisode,
        .map = gamemap,
        .gamestate = (int) gamestate,
        .menu = menuactive,
        .demo = demoplayback,
        .palette = video.palette,
        .backlight = video.backlight,
        .keys_dropped = doom_keys_dropped,
        .zone_needed = needed,
        .zone_needed_peak = needed_peak,
        .zone_cache = cache,
        .heap_internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
        .heap_internal_least = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
        .heap_psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
        .heap_psram_least = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
    };
}
