/*
    The console for device tests (ADR-001): commands in, '@' lines out, on the UART the CH343 brings to the USB port.
    tools/remote_control/rc_run.py drives it. The snap's lines are OpenTrickler's (`@snap <w> <h> mono_rows`, then
    `@sd <base64>`), so one decoder reads both units; each snap and state also says what the screen shows (`@screen`).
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
#include "anim_probe.h"
#include "console.h"
#include "display.h"
#include "frame.h"
#include "grey_probe.h"
#include "knob.h"
#include "message_store.h"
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
    static uint8_t rows[DISPLAY_FRAME_BYTES];
    char what[FRAME_WHAT_MAX];
    frame_copy(rows, what, NULL);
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
    static uint8_t rows[DISPLAY_FRAME_BYTES];
    char line[CONSOLE_SNAP_CHUNK / 3 * 4 + 1];
    char what[FRAME_WHAT_MAX];
    frame_copy(rows, what, NULL);
    printf("@screen %s\n", what);
    printf("@snap %d %d mono_rows\n", DISPLAY_WIDTH, DISPLAY_HEIGHT);
    for (size_t at = 0; at < sizeof(rows); at += CONSOLE_SNAP_CHUNK) {
        size_t piece = sizeof(rows) - at < CONSOLE_SNAP_CHUNK ? sizeof(rows) - at : CONSOLE_SNAP_CHUNK;
        console_base64(rows + at, piece, line);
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


// `grey <s> <hz> <0|1|2> [steps]`: the grey probe (bars in step, bars spread, the picture) in steps frames a cycle
// (7 when not given), then the rate it reached
static void console_grey(char *args) {
    unsigned long seconds = 0, hz = 0, mode = 3, steps = 7;
    int n = args == NULL ? 0 : sscanf(args, "%lu %lu %lu %lu", &seconds, &hz, &mode, &steps);
    if (n < 3 || seconds < 1 || seconds > 120 || hz < 1 || hz > 1000 || mode > 2 || steps < 2 ||
        steps > GREY_STEPS_MAX) {
        console_err("grey <1-120 s> <1-1000 Hz> <0 bars|1 bars spread|2 picture> [steps 2-15]");
        return;
    }
    ui_request_grey((uint32_t) seconds, (uint32_t) hz, (int) mode, (uint32_t) steps);
    TickType_t start = xTaskGetTickCount();
    while (!ui_grey_finished()) {
        if (xTaskGetTickCount() - start > pdMS_TO_TICKS((seconds + 5) * 1000)) {
            console_err("the UI did not finish the probe in time");
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    grey_probe_result_t result;
    grey_probe_last(&result);
    printf("@grey frames=%lu hz=%lu.%lu send_us=%lu\n", (unsigned long) result.frames,
           (unsigned long) (result.hz_x10 / 10), (unsigned long) (result.hz_x10 % 10), (unsigned long) result.send_us);
    console_ok();
}


// `greyimg <row> <digits>`: GREY_ROWS_A_LINE rows of the grey probe's picture, a hex digit a pixel
static void console_greyimg(char *args) {
    char *digits = args ? strchr(args, ' ') : NULL;
    if (digits == NULL || !grey_probe_set_rows(atoi(args), digits + 1)) {
        console_err("greyimg <first row, a multiple of 8> <8 rows of 128 hex digits>");
        return;
    }
    console_ok();
}


// `anim <s> <banner|step|gif|ray> [bayer|diffuse] [rate]`: the animation probe, then its rates
static void console_anim(char *args) {
    static const char *demos[] = {"banner", "step", "gif", "ray", "contrast"};
    char *seconds_text = args ? strtok(args, " ") : NULL;
    char *demo_text = strtok(NULL, " ");
    char *dither_text = strtok(NULL, " ");
    char *rate_text = strtok(NULL, " ");
    char *gamma_text = strtok(NULL, " ");
    int gamma = gamma_text ? atoi(gamma_text) : 0;
    int seconds = seconds_text ? atoi(seconds_text) : 0;
    int demo = -1;
    for (int idx = 0; demo_text != NULL && idx < 5; idx += 1) {
        if (strcmp(demo_text, demos[idx]) == 0) {
            demo = idx;
        }
    }
    int dither = dither_text == NULL || strcmp(dither_text, "bayer") == 0 ? ANIM_BAYER
                 : strcmp(dither_text, "diffuse") == 0                  ? ANIM_DIFFUSE
                                                                         : -1;
    int rate = rate_text ? atoi(rate_text) : 0;
    if (seconds < 1 || seconds > 300 || demo < 0 || dither < 0 || rate < 0 || rate > 500 || gamma < 0 ||
        gamma > 400) {
        console_err("anim <1-300 s> <banner|step|gif|ray|contrast> [bayer|diffuse] [px/s or frames/s, 0 default] [gamma x100]");
        return;
    }
    if (demo == ANIM_GIF && anim_probe_gif_frames() == 0) {
        console_err("no clip: send one with animgif");
        return;
    }
    ui_request_anim((uint32_t) seconds, demo, dither, (uint32_t) rate, (uint32_t) gamma);
    TickType_t start = xTaskGetTickCount();
    while (!ui_anim_finished()) {
        if (xTaskGetTickCount() - start > pdMS_TO_TICKS((seconds + 5) * 1000)) {
            console_err("the UI did not finish the probe in time");
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    anim_probe_result_t result;
    anim_probe_last(&result);
    printf("@anim frames=%lu hz=%lu.%lu render_us=%lu send_us=%lu contrast=%u\n", (unsigned long) result.frames,
           (unsigned long) (result.hz_x10 / 10), (unsigned long) (result.hz_x10 % 10),
           (unsigned long) result.render_us, (unsigned long) result.send_us, (unsigned) result.contrast);
    console_ok();
}


// `animgif <frame> <part> <base64>`: 16 rows of a clip's frame; `animtext <utf8>`: the banner's text
static void console_animgif(char *args) {
    char *frame_text = args ? strtok(args, " ") : NULL;
    char *part_text = strtok(NULL, " ");
    char *data = strtok(NULL, " ");
    if (frame_text == NULL || part_text == NULL || data == NULL ||
        !anim_probe_set_gif(atoi(frame_text), atoi(part_text), data)) {
        console_err("animgif <frame, in order> <part 0-3> <base64 of 16 rows of grey bytes>");
        return;
    }
    console_ok();
}


static void console_help(void) {
    printf("@help state: the test screen's counts, the flip, dropped events, the LEDs, the messages; then @screen\n");
    printf("@help press <cw|ccw|click|back> [n]: as if the knob or Back gave it, n times; waits until drawn\n");
    printf("@help snap: what the screen shows (@screen), then the frame as sent to the panel\n");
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
    printf("@help grey <s> <hz> <0|1|2> [steps]: a probe: grey by frame-rate control, the frame written hz times a "
           "second, steps frames a cycle (7): a bar a level in step (0) or each pixel at its own phase (1), or the "
           "picture (2); then the rate reached\n");
    printf("@help greyimg <row> <digits>: 8 rows of grey's picture from that row, a hex digit (a level) a pixel\n");
    printf("@help anim <s> <banner|step|gif|ray|contrast> [bayer|diffuse] [rate] [gamma]: a probe: animation in grey at 60 Hz; "
           "the banner's px/s or the clip's frames/s; gamma in hundredths; the ray caster takes the knob, Back ends any\n");
    printf("@help animgif <frame> <part> <base64>: 16 rows (part 0-3) of a clip's frame, frames in order\n");
    printf("@help animtext <text>: the banner's text, UTF-8\n");
    printf("@help contrast <0-63>: the panel's contrast (a probe, not stored; 63 at the start)\n");
    printf("@help restart\n");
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
    else if (strcmp(line, "grey") == 0) {
        console_grey(args);
    }
    else if (strcmp(line, "anim") == 0) {
        console_anim(args);
    }
    else if (strcmp(line, "contrast") == 0) {
        int level = args ? atoi(args) : -1;
        if (args == NULL || level < 0 || level > 63) {
            console_err("contrast <0-63> (not stored; 63 at the start)");
        }
        else {
            ui_request_contrast((uint8_t) level);
            vTaskDelay(pdMS_TO_TICKS(150));     // the UI takes requests every 50 ms
            console_ok();
        }
    }
    else if (strcmp(line, "animgif") == 0) {
        console_animgif(args);
    }
    else if (strcmp(line, "animtext") == 0) {
        if (anim_probe_set_text(args)) {
            console_ok();
        }
        else {
            console_err("animtext <text, UTF-8, under 250 bytes>");
        }
    }
    else if (strcmp(line, "greyimg") == 0) {
        console_greyimg(args);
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
