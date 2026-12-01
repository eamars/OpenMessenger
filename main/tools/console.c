/*
    The console for device tests (ADR-001): commands in, '@' lines out, on the UART the CH343 brings to the USB port.
    tools/remote_control/rc_run.py drives it. The snap's lines are OpenTrickler's (`@snap <w> <h> mono_rows`, then
    `@sd <base64>`), so one decoder reads both units; a picture with grey (ADR-003) is `@snap <w> <h> grey8 bright=<0|1>`,
    a byte a pixel as drawn (0 ink, 255 the glass). Each snap and state also says what the screen shows (`@screen`).
*/
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_system.h"

#include "app_cfg.h"
#include "board.h"
#include "clock.h"
#include "console.h"
#include "display.h"
#include "doom_slot.h"
#include "frame.h"
#include "grey_demo.h"
#include "knob.h"
#include "message_store.h"
#include "mini12864.h"
#include "ui.h"
#include "wifi.h"

#define TAG "Console"

#define CONSOLE_UART CONFIG_ESP_CONSOLE_UART_NUM
// A post's line: its text of up to 2,000 bytes, escaped, and room to see that it is over the limit
#define CONSOLE_LINE_MAX 4400
// A press waits this long, at most, for the UI to have drawn what it caused, so a snap after it is current
#define CONSOLE_PRESS_WAIT_MS 2000
// Bytes of the frame a `@sd` line carries: 48 bytes are 64 characters of base64
#define CONSOLE_SNAP_CHUNK 48


static void console_ok(void) {
    printf("@ok\n");
}


static void console_err(const char *why) {
    printf("@err %s\n", why);
}


static void console_base64(const uint8_t *in, size_t len, char *out) {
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


static void console_state(void) {
    ui_state_t state;
    ui_get_state(&state);
    uint32_t backlight, knob1, knob2;
    board_leds_get(&backlight, &knob1, &knob2);
    static uint8_t pixels[MINI12864_PIXELS];
    char what[FRAME_WHAT_MAX];
    frame_copy(pixels, what, NULL);
    printf("@state turns=%ld clicks=%lu backs=%lu last=%s flipped=%d dropped=%lu leds=%06lx,%06lx,%06lx "
           "messages=%u unread=%u hellos=%lu test=%d idle_after=%lu level=%u\n",
           (long) state.turns, (unsigned long) state.clicks, (unsigned long) state.backs,
           state.any ? knob_event_name(state.last) : "none", state.flipped ? 1 : 0, (unsigned long) knob_dropped(),
           (unsigned long) backlight, (unsigned long) knob1, (unsigned long) knob2,
           (unsigned) message_store_count(), (unsigned) message_store_unread(), (unsigned long) state.hellos_waiting,
           state.test ? 1 : 0, (unsigned long) state.idle_after_s, (unsigned) state.clock_level);
    printf("@screen %s\n", what);
    console_ok();
}


static void console_snap(void) {
    static uint8_t pixels[MINI12864_PIXELS];
    static uint8_t rows[DISPLAY_FRAME_BYTES];
    char line[CONSOLE_SNAP_CHUNK / 3 * 4 + 1];
    char what[FRAME_WHAT_MAX];
    bool bright = true;
    bool grey = frame_copy(pixels, what, &bright);
    printf("@screen %s\n", what);
    // A one-bit picture as before, 1 ink; one with grey a byte a pixel
    const uint8_t *data = pixels;
    size_t len = sizeof(pixels);
    if (grey) {
        printf("@snap %d %d grey8 bright=%d\n", DISPLAY_WIDTH, DISPLAY_HEIGHT, bright ? 1 : 0);
    }
    else {
        frame_to_rows(pixels, rows);
        data = rows;
        len = sizeof(rows);
        printf("@snap %d %d mono_rows\n", DISPLAY_WIDTH, DISPLAY_HEIGHT);
    }
    for (size_t at = 0; at < len; at += CONSOLE_SNAP_CHUNK) {
        size_t piece = len - at < CONSOLE_SNAP_CHUNK ? len - at : CONSOLE_SNAP_CHUNK;
        console_base64(data + at, piece, line);
        printf("@sd %s\n", line);
    }
    console_ok();
}


static void console_press(char *args) {
    char *what = strtok(args, " ");
    char *count_text = strtok(NULL, " ");
    static const knob_event_t events[] = {KNOB_CW, KNOB_CCW, KNOB_CLICK, KNOB_BACK};
    int found = -1;
    for (size_t idx = 0; what != NULL && idx < sizeof(events) / sizeof(events[0]); idx += 1) {
        if (strcmp(what, knob_event_name(events[idx])) == 0) {
            found = (int) idx;
        }
    }
    if (found < 0) {
        console_err("press <cw|ccw|click|back> [n]");
        return;
    }
    int count = count_text ? atoi(count_text) : 1;
    if (count < 1 || count > 100) {
        console_err("n from 1 to 100");
        return;
    }
    uint32_t target = ui_handled() + (uint32_t) count;
    for (int i = 0; i < count; i += 1) {
        while (!knob_inject(events[found])) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
    TickType_t start = xTaskGetTickCount();
    while ((int32_t) (ui_handled() - target) < 0) {
        if (xTaskGetTickCount() - start > pdMS_TO_TICKS(CONSOLE_PRESS_WAIT_MS)) {
            console_err("the UI did not take the presses in time");
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    console_ok();
}


static void console_flip(char *args) {
    if (args == NULL || (strcmp(args, "0") != 0 && strcmp(args, "1") != 0)) {
        console_err("flip <0|1>");
        return;
    }
    ui_request_flip(strcmp(args, "1") == 0);
    vTaskDelay(pdMS_TO_TICKS(150));     // the UI takes requests every 50 ms
    console_ok();
}


static void console_led(char *args) {
    uint32_t colours[3];
    board_leds_get(&colours[0], &colours[1], &colours[2]);
    char *word = strtok(args, " ");
    for (int idx = 0; idx < 3 && word != NULL; idx += 1) {
        char *end;
        unsigned long value = strtoul(word, &end, 16);
        if (*end != '\0' || value > 0xffffff) {
            console_err("led <backlight RRGGBB> [knob1 RRGGBB] [knob2 RRGGBB]");
            return;
        }
        colours[idx] = (uint32_t) value;
        word = strtok(NULL, " ");
    }
    if (board_leds_set(colours[0], colours[1], colours[2]) != ESP_OK) {
        console_err("the LED chain refused");
        return;
    }
    console_ok();
}


static void console_pins(void) {
    int en1, en2, click, back;
    knob_levels(&en1, &en2, &click, &back);
    printf("@pins en1=%d en2=%d click=%d back=%d\n", en1, en2, click, back);
    console_ok();
}


// A post's words, in place: a backslash and n is a newline, two backslashes are one
static size_t console_unescape(char *text) {
    size_t out = 0;
    for (size_t in = 0; text[in] != '\0'; in += 1) {
        if (text[in] == '\\' && text[in + 1] == 'n') {
            text[out++] = '\n';
            in += 1;
        }
        else if (text[in] == '\\' && text[in + 1] == '\\') {
            text[out++] = '\\';
            in += 1;
        }
        else {
            text[out++] = text[in];
        }
    }
    text[out] = '\0';
    return out;
}


static void console_post(char *args, bool torn) {
    char *text = args ? strchr(args, ' ') : NULL;
    if (text == NULL) {
        console_err(torn ? "torn <from> <text>" : "post <from> <text>, a backslash and n for a newline");
        return;
    }
    *text = '\0';
    text += 1;
    size_t text_len = console_unescape(text);
    if (torn) {
        esp_err_t err = message_store_write_torn(args, text);
        if (err != ESP_OK) {
            console_err(esp_err_to_name(err));
            return;
        }
        console_ok();
        return;
    }
    uint32_t id;
    char why[128];
    if (!message_store_post(args, strlen(args), text, text_len, clock_now(), &id, why, sizeof(why))) {
        console_err(why);
        return;
    }
    printf("@posted %lu\n", (unsigned long) id);
    console_ok();
}


// A reply line built whole, then written by one call: another task's log line, written between two calls, landed
// inside an `@msg` line after a restart and broke its JSON (gate 3, 2026-11-23). One printf is written whole
#define CONSOLE_OUT_MAX 16384           // a text of 2,000 bytes escaped is at most 12,000
static char console_out[CONSOLE_OUT_MAX];
static size_t console_out_n;


static void console_out_add(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void console_out_add(const char *format, ...) {
    if (console_out_n >= sizeof(console_out)) {
        return;
    }
    va_list args;
    va_start(args, format);
    int n = vsnprintf(console_out + console_out_n, sizeof(console_out) - console_out_n, format, args);
    va_end(args);
    if (n > 0) {
        console_out_n += (size_t) n;
        if (console_out_n > sizeof(console_out) - 1) {
            console_out_n = sizeof(console_out) - 1;
        }
    }
}


static void console_out_json(const char *text, size_t len) {
    console_out_add("\"");
    for (size_t idx = 0; idx < len; idx += 1) {
        unsigned char c = (unsigned char) text[idx];
        if (c == '"' || c == '\\') {
            console_out_add("\\%c", c);
        }
        else if (c == '\n') {
            console_out_add("\\n");
        }
        else if (c < 0x20) {
            console_out_add("\\u%04x", c);
        }
        else {
            console_out_add("%c", c);
        }
    }
    console_out_add("\"");
}


static void console_out_line(void) {
    printf("%s\n", console_out);
    console_out_n = 0;
    console_out[0] = '\0';
}


// Every message kept, newest first, one JSON object a line; or all of them erased
static void console_messages(char *args) {
    if (args != NULL && strcmp(args, "clear") == 0) {
        esp_err_t err = message_store_clear();
        if (err != ESP_OK) {
            console_err(esp_err_to_name(err));
            return;
        }
        console_ok();
        return;
    }
    static message_t message;
    for (size_t idx = 0; message_store_copy(idx, &message); idx += 1) {
        console_out_add("@msg {\"id\":%lu,\"read\":%s,\"time\":%lld,\"from\":", (unsigned long) message.id,
                        message.read ? "true" : "false", (long long) message.time);
        console_out_json(message.from, message.from_len);
        console_out_add(",\"text\":");
        console_out_json(message.text, message.text_len);
        console_out_add("}");
        console_out_line();
    }
    console_ok();
}


static void console_test(char *args) {
    if (args == NULL || (strcmp(args, "0") != 0 && strcmp(args, "1") != 0)) {
        console_err("test <0|1>");
        return;
    }
    ui_request_test(strcmp(args, "1") == 0);
    vTaskDelay(pdMS_TO_TICKS(150));     // the UI takes requests every 50 ms
    console_ok();
}


// `idle`: go idle now; `idle <s>`: "Idle after", as the menu sets it
static void console_idle(char *args) {
    if (args == NULL) {
        ui_request_idle();
    }
    else {
        char *end = NULL;
        unsigned long seconds = strtoul(args, &end, 10);
        if (end == args || *end != '\0' || !ui_request_idle_after((uint32_t) seconds)) {
            console_err("idle [30|60|300|900|3600|0]");
            return;
        }
    }
    vTaskDelay(pdMS_TO_TICKS(150));     // the UI takes requests every 50 ms
    console_ok();
}


static void console_wifi(char *args) {
    if (args != NULL && strcmp(args, "reset") == 0) {
        wifi_request_setup();
        console_ok();
        return;
    }
    if (args != NULL) {
        console_err("wifi [reset]");
        return;
    }
    // JSON: a network's name may hold spaces
    wifi_status_t status;
    wifi_get_status(&status);
    console_out_add("@wifi {\"state\":\"%s\",\"network\":", wifi_state_name(status.state));
    console_out_json(status.network, strlen(status.network));
    console_out_add(",\"address\":\"%s\",\"host\":\"%s\",\"setup\":\"%s\",\"pop\":\"%s\"}", status.address,
                    status.host, status.setup_name, status.pop);
    console_out_line();
    console_ok();
}


// `demo <s> <levels|picture|clip|ray> [bayer|diffuse] [frames a second]`: a driver's demo, then its timings
static void console_demo(char *args) {
    char *seconds_text = args ? strtok(args, " ") : NULL;
    char *demo_text = strtok(NULL, " ");
    char *dither_text = strtok(NULL, " ");
    char *rate_text = strtok(NULL, " ");
    int seconds = seconds_text ? atoi(seconds_text) : 0;
    int demo = -1;
    for (int idx = 0; demo_text != NULL && idx < DEMOS; idx += 1) {
        if (strcmp(demo_text, grey_demo_name((grey_demo_t) idx)) == 0) {
            demo = idx;
        }
    }
    // A still is diffused, a moving picture ordered, unless said otherwise (the owner's verdicts, ADR-003)
    bool still = demo == DEMO_LEVELS || demo == DEMO_PICTURE;
    if (dither_text != NULL) {
        still = strcmp(dither_text, "diffuse") == 0;
        if (!still && strcmp(dither_text, "bayer") != 0) {
            demo = -1;
        }
    }
    int rate = rate_text ? atoi(rate_text) : 0;
    if (seconds < 1 || seconds > 300 || demo < 0 || rate < 0 || rate > 60) {
        console_err("demo <1-300 s> <levels|picture|clip|ray|fields|colour> [bayer|diffuse] [frames a second, 0-60]");
        return;
    }
    if ((demo == DEMO_PICTURE || demo == DEMO_CLIP) && grey_demo_clip_frames() == 0) {
        console_err("no clip: send one with clip");
        return;
    }
    ui_request_demo((uint32_t) seconds, demo, still, (uint32_t) rate);
    TickType_t start = xTaskGetTickCount();
    while (!ui_demo_finished()) {
        if (xTaskGetTickCount() - start > pdMS_TO_TICKS((seconds + 5) * 1000)) {
            console_err("the UI did not finish the demo in time");
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    grey_demo_result_t r;
    grey_demo_last(&r);
    printf("@demo frames=%lu hz=%lu.%lu draw_us=%lu present_us=%lu convert_us=%lu refresh_hz=%lu.%lu refresh_us=%lu "
           "send_us=%lu\n",
           (unsigned long) r.frames, (unsigned long) (r.hz_x10 / 10), (unsigned long) (r.hz_x10 % 10),
           (unsigned long) r.draw_us, (unsigned long) r.present_us, (unsigned long) r.convert_us,
           (unsigned long) (r.refresh_hz_x10 / 10), (unsigned long) (r.refresh_hz_x10 % 10),
           (unsigned long) r.refresh_us, (unsigned long) r.send_us);
    console_ok();
}


// `clip <frame> <part> <base64>`: 16 rows of a clip's frame
static void console_clip(char *args) {
    char *frame_text = args ? strtok(args, " ") : NULL;
    char *part_text = strtok(NULL, " ");
    char *data = strtok(NULL, " ");
    if (frame_text == NULL || part_text == NULL || data == NULL ||
        !grey_demo_set_clip(atoi(frame_text), atoi(part_text), data)) {
        console_err("clip <frame, in order> <part 0-3> <base64 of 16 rows of grey bytes>");
        return;
    }
    console_ok();
}


// `display [contrast <0-63>] [gamma <100-250>]`: the driver's settings, set (not stored), and its counts
static void console_display(char *args) {
    int contrast = -1;
    int gamma = -1;
    char *word = args ? strtok(args, " ") : NULL;
    while (word != NULL) {
        char *value = strtok(NULL, " ");
        int n = value ? atoi(value) : -1;
        if (strcmp(word, "contrast") == 0 && value != NULL && n >= 0 && n <= MINI12864_CONTRAST_MAX) {
            contrast = n;
        }
        else if (strcmp(word, "gamma") == 0 && value != NULL && n >= MINI12864_GAMMA_MIN && n <= MINI12864_GAMMA_MAX) {
            gamma = n;
        }
        else {
            console_err("display [contrast <0-63>] [gamma <100-250>] (not stored: the menu's Display stores them)");
            return;
        }
        word = strtok(NULL, " ");
    }
    if (contrast >= 0 || gamma >= 0) {
        ui_request_display(contrast, gamma);
        vTaskDelay(pdMS_TO_TICKS(150));     // the UI takes requests every 50 ms
    }
    mini12864_settings_t settings;
    mini12864_get_settings(&settings);
    mini12864_stats_t stats;
    mini12864_stats(&stats);
    frame_times_t times;
    frame_times(&times);
    uint32_t heap_max = 0;
    uint32_t heap_free = 0;
    frame_lvgl_heap(&heap_max, &heap_free);
    printf("@lvgl screens=%lu kept=%lu made=%lu build_us=%lu build_us_max=%lu draw_us=%lu draw_us_max=%lu "
           "lvgl_heap_max=%lu lvgl_free_biggest=%lu dsc=%lu bitmaps=%lu bitmap_us=%lu "
           "layout_us=%lu render_us=%lu areas=%lu\n",
           (unsigned long) times.screens, (unsigned long) times.kept, (unsigned long) times.made,
           (unsigned long) times.build_us, (unsigned long) times.build_us_max,
           (unsigned long) times.draw_us, (unsigned long) times.draw_us_max, (unsigned long) heap_max,
           (unsigned long) heap_free, (unsigned long) times.dsc_calls, (unsigned long) times.bitmap_calls,
           (unsigned long) times.bitmap_us, (unsigned long) times.layout_us, (unsigned long) times.render_us,
           (unsigned long) times.areas);
    printf("@display contrast=%u gamma=%u grey=%d presents=%lu present_us=%lu present_us_max=%lu refreshes=%lu "
           "pages=%lu refresh_us=%lu refresh_us_max=%lu send_us=%lu\n",
           (unsigned) settings.contrast, (unsigned) settings.gamma_x100, stats.grey ? 1 : 0,
           (unsigned long) stats.presents, (unsigned long) stats.present_us, (unsigned long) stats.present_us_max,
           (unsigned long) stats.refreshes, (unsigned long) stats.pages, (unsigned long) stats.refresh_us,
           (unsigned long) stats.refresh_us_max, (unsigned long) stats.send_us);
    console_ok();
}


static void console_help(void) {
    printf("@help state: the test screen's counts, the flip, dropped events, the LEDs, the messages; then @screen\n");
    printf("@help press <cw|ccw|click|back> [n]: as if the knob or Back gave it, n times; waits until drawn\n");
    printf("@help snap: what the screen shows (@screen), then the picture presented: one bit as mono_rows, with "
           "grey as grey8\n");
    printf("@help post <from> <text>: a message, as an agent's (a backslash and n for a newline)\n");
    printf("@help messages [clear]: every message kept, newest first, as JSON; or erase them all\n");
    printf("@help torn <from> <text>: half a record written, as a power cut leaves it; restart after it\n");
    printf("@help test <0|1>: gate 1's test screen, or back to the list\n");
    printf("@help idle [s]: the idle clock now; or Idle after in seconds (30, 60, 300, 900, 3600, 0 never), stored\n");
    printf("@help flip <0|1>: the picture turned 180 degrees, or back (not stored)\n");
    printf("@help led <backlight> [knob1] [knob2]: colours as RRGGBB (not stored)\n");
    printf("@help pins: the knob's, the click's and Back's levels now, 1 high (all 1 at rest)\n");
    printf("@help clock: set or not, the local time, whether the NTP server answered\n");
    printf("@help wifi [reset]: the state, network, address, names and the set-up's PoP; or forget it and set up\n");
    printf("@help demo <s> <levels|picture|clip|ray|fields|colour> [bayer|diffuse] [fps]: a driver's demo in grey "
           "(ADR-003): the 8 levels, the clip's first frame, the clip looped, a ray caster on the knob; fields, a probe "
           "of colour (the backlight red and blue in turn, fps fields a second); colour, the colour calibration page on "
           "the knob; Back ends any; then its timings\n");
    printf("@help clip <frame> <part> <base64>: 16 rows (part 0-3) of a clip's frame, a grey byte a pixel, frames in "
           "order\n");
    printf("@help display [contrast <0-63>] [gamma <100-250>]: the panel's settings, set but not stored (the menu's "
           "Display stores them), and the driver's counts and timings\n");
    printf("@help restart\n");
    printf("@help doom: a restart into Doom's firmware in the second slot (ADR-004); every restart from it comes back\n");
    console_ok();
}


static void console_run(char *line) {
    char *args = strchr(line, ' ');
    if (args != NULL) {
        *args = '\0';
        args += 1;
        while (*args == ' ') {
            args += 1;
        }
        if (*args == '\0') {
            args = NULL;
        }
    }
    if (strcmp(line, "state") == 0) {
        console_state();
    }
    else if (strcmp(line, "press") == 0) {
        console_press(args ? args : "");
    }
    else if (strcmp(line, "snap") == 0) {
        console_snap();
    }
    else if (strcmp(line, "post") == 0) {
        console_post(args, false);
    }
    else if (strcmp(line, "torn") == 0) {
        console_post(args, true);
    }
    else if (strcmp(line, "messages") == 0) {
        console_messages(args);
    }
    else if (strcmp(line, "test") == 0) {
        console_test(args);
    }
    else if (strcmp(line, "idle") == 0) {
        console_idle(args);
    }
    else if (strcmp(line, "flip") == 0) {
        console_flip(args);
    }
    else if (strcmp(line, "led") == 0) {
        console_led(args ? args : "");
    }
    else if (strcmp(line, "pins") == 0) {
        console_pins();
    }
    else if (strcmp(line, "wifi") == 0) {
        console_wifi(args);
    }
    else if (strcmp(line, "clock") == 0) {
        char text[96];
        clock_describe(text, sizeof(text));
        printf("@clock %s\n", text);
        console_ok();
    }
    else if (strcmp(line, "demo") == 0) {
        console_demo(args);
    }
    else if (strcmp(line, "clip") == 0) {
        console_clip(args);
    }
    else if (strcmp(line, "display") == 0) {
        console_display(args);
    }
    else if (strcmp(line, "help") == 0) {
        console_help();
    }
    else if (strcmp(line, "restart") == 0) {
        console_ok();
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(50));
        esp_restart();
    }
    else if (strcmp(line, "doom") == 0) {
        // ADR-004: a restart into Doom's firmware; it returns only when the second slot holds no Doom
        if (!doom_slot_installed()) {
            console_err("no Doom in the second slot: scripts\\flash_doom.ps1 writes it");
        }
        else {
            console_ok();
            fflush(stdout);
            esp_err_t err = doom_slot_start();
            console_err(esp_err_to_name(err));
        }
    }
    else {
        console_err("unknown command; help lists them");
    }
    fflush(stdout);
}


static void console_task(void *arg) {
    static char line[CONSOLE_LINE_MAX];
    size_t len = 0;
    bool too_long = false;
    while (true) {
        uint8_t byte;
        if (uart_read_bytes(CONSOLE_UART, &byte, 1, portMAX_DELAY) != 1) {
            continue;
        }
        if (byte == '\r' || byte == '\n') {
            if (too_long) {
                console_err("the line is longer than the console takes");
                fflush(stdout);
            }
            else if (len > 0) {
                line[len] = '\0';
                console_run(line);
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


esp_err_t console_start(void) {
    ESP_RETURN_ON_ERROR(uart_driver_install(CONSOLE_UART, 4096, 0, 0, NULL, 0), TAG, "UART driver");
    // printf and the log through the driver too, so they never interleave with it inside a line
    uart_vfs_dev_use_driver(CONSOLE_UART);
    BaseType_t made = xTaskCreate(console_task, "console", CONSOLE_TASK_STACK, NULL, CONSOLE_TASK_PRIORITY, NULL);
    ESP_RETURN_ON_FALSE(made == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    return ESP_OK;
}
