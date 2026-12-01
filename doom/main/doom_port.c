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

#include "doom_cfg.h"
#include "doom_hud.h"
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

static QueueHandle_t doom_keys;
static QueueHandle_t doom_asks;
static volatile uint32_t doom_keys_dropped;


esp_err_t doom_port_init(void) {
    doom_keys = xQueueCreate(DOOM_KEY_QUEUE_LENGTH, sizeof(doom_key_t));
    doom_asks = xQueueCreate(1, sizeof(doom_ask_t));
    ESP_RETURN_ON_FALSE(doom_keys != NULL && doom_asks != NULL, ESP_ERR_NO_MEM, TAG, "queues");
    ESP_RETURN_ON_FALSE(doom_hud_init(), ESP_ERR_INVALID_STATE, TAG, "the HUD's fonts");
    return doom_wad_map();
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
    case DOOM_ASK_CRASH: {
        volatile int *nowhere = NULL;
        *nowhere = 1;
        break;
    }
    }
}


// Each of the game's tics: the keys and the request waiting, as events for the engine
void I_StartTic(void) {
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
