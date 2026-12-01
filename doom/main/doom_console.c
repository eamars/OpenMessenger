/*
    Doom's console (ADR-004): a command a line in, '@' lines out, each reply line written whole by one printf (the log
    shares the port). The snap's lines are the pager's (`@snap 128 64 grey8 bright=0`, then `@sd <base64>`), so
    rc_run.py reads both firmwares' snaps the same way.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "esp_check.h"
#include "esp_system.h"

#include "knob.h"
#include "mini12864.h"

#include "doom_cfg.h"
#include "doom_console.h"
#include "doom_hud.h"
#include "doom_pad.h"
#include "doom_port.h"
#include "doom_video.h"

#define TAG "DoomConsole"

#define DOOM_CONSOLE_UART CONFIG_ESP_CONSOLE_UART_NUM
#define DOOM_CONSOLE_LINE_MAX 128
// Bytes of the frame a `@sd` line carries: 48 bytes are 64 characters of base64
#define DOOM_CONSOLE_SNAP_CHUNK 48

// PrBoom's gamestate_t, in words
static const char *const doom_console_states[] = {"level", "intermission", "finale", "demoscreen"};


static void doom_console_ok(void) {
    printf("@ok\n");
}


static void doom_console_err(const char *why) {
    printf("@err %s\n", why);
}


static void doom_console_base64(const uint8_t *in, size_t len, char *out) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t n = (uint32_t) in[i] << 16;
        if (i + 1 < len) {
            n |= (uint32_t) in[i + 1] << 8;
        }
        if (i + 2 < len) {
            n |= in[i + 2];
        }
        out[o++] = digits[(n >> 18) & 63];
        out[o++] = digits[(n >> 12) & 63];
        out[o++] = i + 1 < len ? digits[(n >> 6) & 63] : '=';
        out[o++] = i + 2 < len ? digits[n & 63] : '=';
    }
    out[o] = '\0';
}


// What the screen shows, in words, as the pager's @screen: rc_run.py names each snap by it
static void doom_console_screen(const doom_stats_t *stats) {
    const char *state = stats->gamestate >= 0 && stats->gamestate < 4 ? doom_console_states[stats->gamestate] : "?";
    printf("@screen doom %s e%dm%d menu=%d demo=%d\n", state, stats->episode, stats->map, stats->menu ? 1 : 0,
           stats->demo ? 1 : 0);
}


static void doom_console_stats(void) {
    doom_stats_t stats;
    doom_port_stats(&stats);
    printf("@doom frames=%lu fps=%lu.%lu engine_us=%lu convert_us=%lu present_us=%lu gametic=%lu keys_dropped=%lu "
           "internal_free=%lu internal_least=%lu psram_free=%lu psram_least=%lu zone_needed=%lu zone_needed_peak=%lu "
           "zone_cache=%lu palette=%d backlight=%06lx\n",
           (unsigned long) stats.frames, (unsigned long) stats.fps_x10 / 10, (unsigned long) stats.fps_x10 % 10,
           (unsigned long) stats.engine_us, (unsigned long) stats.convert_us, (unsigned long) stats.present_us,
           (unsigned long) stats.gametic, (unsigned long) stats.keys_dropped,
           (unsigned long) stats.heap_internal_free, (unsigned long) stats.heap_internal_least,
           (unsigned long) stats.heap_psram_free, (unsigned long) stats.heap_psram_least,
           (unsigned long) stats.zone_needed, (unsigned long) stats.zone_needed_peak, (unsigned long) stats.zone_cache,
           stats.palette, (unsigned long) stats.backlight);
    doom_console_screen(&stats);
    doom_console_ok();
}


// What the frame showed of Doom's menu: `@menu none`, `@menu list focus=<i> title=<t>` and a `@menurow` a row, or
// `@menu question text=<t>` with its line breaks as "\n"
static void doom_console_menu(const doom_menu_t *menu) {
    if (menu->kind == DOOM_MENU_LIST) {
        printf("@menu list focus=%d title=%s\n", menu->focus, menu->title);
        for (int i = 0; i < menu->count; i++) {
            const doom_menu_row_t *row = &menu->rows[i];
            printf("@menurow available=%d value=%s label=%s\n", row->available ? 1 : 0, row->value, row->label);
        }
    }
    else if (menu->kind == DOOM_MENU_QUESTION) {
        char text[DOOM_MENU_QUESTION_MAX * 2];
        size_t len = 0;
        for (const char *c = menu->question; *c != '\0' && len + 3 < sizeof(text); c++) {
            if (*c == '\n') {
                text[len++] = '\\';
                text[len++] = 'n';
            }
            else {
                text[len++] = *c;
            }
        }
        text[len] = '\0';
        printf("@menu question text=%s\n", text);
    }
    else {
        printf("@menu none\n");
    }
}


static void doom_console_snap(void) {
    static uint8_t pixels[MINI12864_PIXELS];
    char line[DOOM_CONSOLE_SNAP_CHUNK / 3 * 4 + 1];
    doom_stats_t stats;
    doom_port_stats(&stats);
    doom_console_screen(&stats);
    // The picture and what its HUD showed, one frame's: a frame is presented under the same lock
    doom_hud_t hud;
    doom_video_lock();
    doom_hud_get(&hud);
    mini12864_copy(pixels, NULL);
    doom_video_unlock();
    printf("@hud shown=%d shade=%d ammo=%d health=%d armour=%d keys=%s message=%s\n", hud.shown ? 1 : 0, hud.shade,
           hud.ammo, hud.health, hud.armour, hud.keys[0] != '\0' ? hud.keys : "-", hud.message);
    doom_console_menu(&hud.menu);
    printf("@snap %d %d grey8 bright=0\n", MINI12864_WIDTH, MINI12864_HEIGHT);
    for (size_t at = 0; at < sizeof(pixels); at += DOOM_CONSOLE_SNAP_CHUNK) {
        size_t piece = sizeof(pixels) - at < DOOM_CONSOLE_SNAP_CHUNK ? sizeof(pixels) - at : DOOM_CONSOLE_SNAP_CHUNK;
        doom_console_base64(pixels + at, piece, line);
        printf("@sd %s\n", line);
    }
    doom_console_ok();
}


// The controller (ADR-007): `pad` its state in one line; `pad forget` drops its pairing; `pad watch <0|1>` prints
// each key it presses or lets go (@padkey)
static void doom_console_pad(char *args) {
    static const char *const states[] = {"off", "looking", "connecting", "connected"};
    char *what = strtok(args, " ");
    if (what != NULL && strcmp(what, "forget") == 0) {
        doom_pad_forget();
        doom_console_ok();
        return;
    }
    if (what != NULL && strcmp(what, "watch") == 0) {
        char *on = strtok(NULL, " ");
        if (on == NULL || (strcmp(on, "0") != 0 && strcmp(on, "1") != 0)) {
            doom_console_err("pad watch <0|1>");
            return;
        }
        doom_pad_watch(on[0] == '1');
        doom_console_ok();
        return;
    }
    if (what != NULL && strcmp(what, "seen") == 0) {
        doom_pad_seen_t seen[DOOM_PAD_SEEN_MAX];
        int count = doom_pad_seen_list(seen, DOOM_PAD_SEEN_MAX);
        for (int i = 0; i < count; i++) {
            const uint8_t *a = seen[i].addr;
            printf("@padseen addr=%02x:%02x:%02x:%02x:%02x:%02x type=%u reports=%02x rssi=%d hid=%d appearance=%04x "
                   "count=%lu name=%s\n", a[5], a[4], a[3], a[2], a[1], a[0], seen[i].addr_type, seen[i].event_types,
                   seen[i].rssi, seen[i].hid ? 1 : 0, seen[i].appearance, (unsigned long) seen[i].count,
                   seen[i].name[0] != '\0' ? seen[i].name : "-");
        }
        doom_console_ok();
        return;
    }
    if (what != NULL) {
        doom_console_err("pad, pad seen, pad forget or pad watch <0|1>");
        return;
    }
    doom_pad_status_t pad;
    doom_pad_status(&pad);
    char last[2 * sizeof(pad.last) + 1];
    for (size_t i = 0; i < sizeof(pad.last); i++) {
        snprintf(last + 2 * i, 3, "%02x", pad.last[i]);
    }
    printf("@pad state=%s name=%s addr=%02x:%02x:%02x:%02x:%02x:%02x interval_us=%lu battery=%d bonded=%d "
           "reports=%lu ignored=%lu lx=%d ly=%d rx=%d ry=%d lt=%d rt=%d hat=%d buttons=%03lx turn=%d move=%d last=%s\n",
           states[pad.state], pad.name[0] != '\0' ? pad.name : "-", pad.addr[0], pad.addr[1], pad.addr[2],
           pad.addr[3], pad.addr[4], pad.addr[5], (unsigned long) pad.interval_us, pad.battery, pad.bonded,
           (unsigned long) pad.reports, (unsigned long) pad.ignored, pad.lx, pad.ly, pad.rx, pad.ry, pad.lt, pad.rt,
           pad.hat, (unsigned long) pad.buttons, pad.turn, pad.move, last);
    doom_console_ok();
}


static void doom_console_key(char *args) {
    char *how = strtok(args, " ");
    char *code = strtok(NULL, " ");
    char *end = NULL;
    long value = code != NULL ? strtol(code, &end, 0) : -1;
    bool down = how != NULL && strcmp(how, "down") == 0;
    bool up = how != NULL && strcmp(how, "up") == 0;
    if (!(down || up) || code == NULL || *end != '\0' || value <= 0 || value > 0x1ff) {
        doom_console_err("key <down|up> <code>: Doom's code, 1 to 511");
        return;
    }
    if (!doom_port_key(down, (int) value)) {
        doom_console_err("the key queue is full");
        return;
    }
    doom_console_ok();
}


static void doom_console_ask(doom_ask_kind_t kind, int a, int b) {
    doom_ask_t ask = {.kind = kind, .a = a, .b = b};
    if (!doom_port_ask(&ask)) {
        doom_console_err("a request already waits for the game's next tic");
        return;
    }
    doom_console_ok();
}


// As the pager's `press`: the knob's events injected, a tenth of a second apart so each lands in its own tics
static void doom_console_press(char *args) {
    static const char *const names[] = {"cw", "ccw", "click", "back"};
    char *what = strtok(args, " ");
    char *count = strtok(NULL, " ");
    int n = count != NULL ? atoi(count) : 1;
    int which = -1;
    for (int i = 0; what != NULL && i < 4; i++) {
        if (strcmp(what, names[i]) == 0) {
            which = i;
        }
    }
    if (which < 0 || n < 1 || n > 50) {
        doom_console_err("press <cw|ccw|click|back> [1-50]");
        return;
    }
    for (int i = 0; i < n; i++) {
        if (!knob_inject((knob_event_t) which)) {
            doom_console_err("the knob's queue is full");
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    doom_console_ok();
}


static void doom_console_help(void) {
    printf("@help key <down|up> <code>: a key pressed or released, by Doom's code (tools/doom_keys sends them)\n");
    printf("@help stats: frames, the frame rate, the times of a frame, the heap at its least; then @screen\n");
    printf("@help snap: what the screen shows (@screen), then the picture presented as grey8\n");
    printf("@help warp <episode> <map>: a new game there\n");
    printf("@help timedemo <1-3>: the WAD's demo played as fast as it can; @timedemo reports its frame rate\n");
    printf("@help save <0-7>, load <0-7>: the game saved to a slot, or loaded from it, by PrBoom's own save\n");
    printf("@help term: a plain serial terminal's keys, roughly: each a short press, f fires; Ctrl+] back here\n");
    printf("@help press <cw|ccw|click|back> [n]: as if the knob or Back gave it, n times, a tenth of a second apart\n");
    printf("@help shade <0-100>: the game darkened under the HUD and the message, per cent (0 none, 100 black)\n");
    printf("@help pad: the Xbox controller's state; pad forget drops its pairing; pad watch <0|1> prints its keys\n");
    printf("@help quit: back to the pager\n");
    printf("@help crash: a deliberate fault, which also comes back to the pager\n");
    printf("@help flash <damage|bonus|suit> <tics>: the player's flash as if hurt, given a pick-up or in the suit, "
           "for the backlight's tint (stats: palette, backlight)\n");
    doom_console_ok();
}


static void doom_console_run(char *line) {
    char *args = strchr(line, ' ');
    if (args != NULL) {
        *args++ = '\0';
    }
    if (strcmp(line, "key") == 0) {
        doom_console_key(args != NULL ? args : "");
    }
    else if (strcmp(line, "shade") == 0) {
        char *end = NULL;
        long percent = args != NULL ? strtol(args, &end, 10) : -1;
        if (args == NULL || *end != '\0' || percent < 0 || percent > 100) {
            doom_console_err("shade <0-100>: the game darkened under the HUD and the message, per cent");
        }
        else {
            doom_hud_set_shade((int) percent);
            doom_console_ok();
        }
    }
    else if (strcmp(line, "pad") == 0) {
        doom_console_pad(args != NULL ? args : "");
    }
    else if (strcmp(line, "press") == 0) {
        doom_console_press(args != NULL ? args : "");
    }
    else if (strcmp(line, "stats") == 0) {
        doom_console_stats();
    }
    else if (strcmp(line, "snap") == 0) {
        doom_console_snap();
    }
    else if (strcmp(line, "warp") == 0) {
        int episode = 0, map = 0;
        if (args == NULL || sscanf(args, "%d %d", &episode, &map) != 2 || episode < 1 || map < 1 || map > 9) {
            doom_console_err("warp <episode> <map>");
        }
        else {
            doom_console_ask(DOOM_ASK_WARP, episode, map);
        }
    }
    else if (strcmp(line, "timedemo") == 0) {
        int demo = args != NULL ? atoi(args) : 0;
        if (demo < 1 || demo > 3) {
            doom_console_err("timedemo <1-3>");
        }
        else {
            doom_console_ask(DOOM_ASK_TIMEDEMO, demo, 0);
        }
    }
    else if (strcmp(line, "save") == 0 || strcmp(line, "load") == 0) {
        int slot = args != NULL ? atoi(args) : -1;
        if (args == NULL || slot < 0 || slot > 7) {
            doom_console_err("save <0-7> or load <0-7>");
        }
        else {
            doom_console_ask(line[0] == 's' ? DOOM_ASK_SAVE : DOOM_ASK_LOAD, slot, 0);
        }
    }
    else if (strcmp(line, "quit") == 0) {
        doom_console_ask(DOOM_ASK_QUIT, 0, 0);
    }
    else if (strcmp(line, "crash") == 0) {
        doom_console_ask(DOOM_ASK_CRASH, 0, 0);
    }
    else if (strcmp(line, "flash") == 0) {
        static const char *const kinds[] = {"damage", "bonus", "suit"};
        char kind[8] = "";
        int tics = -1;
        int which = -1;
        if (args != NULL && sscanf(args, "%7s %d", kind, &tics) == 2) {
            for (int i = 0; i < 3; i++) {
                which = strcmp(kind, kinds[i]) == 0 ? i : which;
            }
        }
        if (which < 0 || tics < 0 || tics > 4000) {
            doom_console_err("flash <damage|bonus|suit> <tics, 0-4000>");
        }
        else {
            doom_console_ask(DOOM_ASK_FLASH, which, tics);
        }
    }
    else if (strcmp(line, "help") == 0) {
        doom_console_help();
    }
    else {
        doom_console_err("unknown command; help lists them");
    }
    fflush(stdout);
}


// A plain serial terminal's keys (`term`), roughly: a terminal sends characters, never a release, so each is a press
// held a moment and kept held while the terminal repeats it. The arrows' escape sequences are the arrows, Enter is
// Enter, a lone Esc is Esc, f fires (a terminal sends no Ctrl alone), Space opens, Ctrl+] goes back to commands
#define DOOM_TERM_HOLD_MS 150
#define DOOM_TERM_POLL_MS 20
#define DOOM_TERM_ESCAPE_MS 30
#define DOOM_TERM_LEAVE 0x1d
#define DOOM_TERM_KEYS 512

static int64_t doom_term_held_until[DOOM_TERM_KEYS];   // ms, 0 when not held

static int64_t doom_term_now_ms(void) {
    return (int64_t) xTaskGetTickCount() * portTICK_PERIOD_MS;
}


static void doom_term_press(int code) {
    if (code <= 0 || code >= DOOM_TERM_KEYS) {
        return;
    }
    if (doom_term_held_until[code] == 0) {
        doom_port_key(true, code);
    }
    doom_term_held_until[code] = doom_term_now_ms() + DOOM_TERM_HOLD_MS;
}


static void doom_term_release(bool all) {
    int64_t now = doom_term_now_ms();
    for (int code = 0; code < DOOM_TERM_KEYS; code++) {
        if (doom_term_held_until[code] != 0 && (all || doom_term_held_until[code] <= now)) {
            doom_term_held_until[code] = 0;
            doom_port_key(false, code);
        }
    }
}


static void doom_term_run(void) {
    printf("@ok\n");
    fflush(stdout);
    while (true) {
        uint8_t byte;
        int got = uart_read_bytes(DOOM_CONSOLE_UART, &byte, 1, pdMS_TO_TICKS(DOOM_TERM_POLL_MS));
        doom_term_release(false);
        if (got != 1) {
            continue;
        }
        if (byte == DOOM_TERM_LEAVE) {
            doom_term_release(true);
            printf("@term left\n");
            fflush(stdout);
            return;
        }
        if (byte == 0x1b) {
            uint8_t seq[2];
            if (uart_read_bytes(DOOM_CONSOLE_UART, seq, 2, pdMS_TO_TICKS(DOOM_TERM_ESCAPE_MS)) == 2 && seq[0] == '[') {
                static const int arrows[] = {0xad, 0xaf, 0xae, 0xac};   // A up, B down, C right, D left
                if (seq[1] >= 'A' && seq[1] <= 'D') {
                    doom_term_press(arrows[seq[1] - 'A']);
                }
                continue;
            }
            doom_term_press(27);
            continue;
        }
        if (byte == '\r' || byte == '\n') {
            doom_term_press(13);
        }
        else if (byte == 'f' || byte == 'F') {
            doom_term_press(0x80 + 0x1d);
        }
        else if (byte == 0x7f || byte == 0x08) {
            doom_term_press(127);
        }
        else if (byte >= ' ' && byte < 0x7f) {
            doom_term_press(byte >= 'A' && byte <= 'Z' ? byte - 'A' + 'a' : byte);
        }
    }
}


static void doom_console_task(void *arg) {
    static char line[DOOM_CONSOLE_LINE_MAX];
    size_t len = 0;
    bool too_long = false;
    while (true) {
        uint8_t byte;
        if (uart_read_bytes(DOOM_CONSOLE_UART, &byte, 1, portMAX_DELAY) != 1) {
            continue;
        }
        if ((byte == '\r' || byte == '\n') && !too_long && len == 4 && memcmp(line, "term", 4) == 0) {
            len = 0;
            doom_term_run();
            continue;
        }
        if (byte == '\r' || byte == '\n') {
            if (too_long) {
                doom_console_err("the line is longer than the console takes");
                fflush(stdout);
            }
            else if (len > 0) {
                line[len] = '\0';
                doom_console_run(line);
            }
            len = 0;
            too_long = false;
            continue;
        }
        if (len < sizeof(line) - 1) {
            line[len++] = (char) byte;
        }
        else {
            too_long = true;
        }
    }
}


esp_err_t doom_console_start(void) {
    ESP_RETURN_ON_ERROR(uart_driver_install(DOOM_CONSOLE_UART, 4096, 0, 0, NULL, 0), TAG, "UART driver");
    // printf and the log through the driver too, so they never interleave with it inside a line
    uart_vfs_dev_use_driver(DOOM_CONSOLE_UART);
    BaseType_t made = xTaskCreatePinnedToCore(doom_console_task, "console", DOOM_CONSOLE_TASK_STACK, NULL,
                                              DOOM_CONSOLE_TASK_PRIORITY, NULL, 0);
    ESP_RETURN_ON_FALSE(made == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    printf("@doom started\n");
    return ESP_OK;
}
