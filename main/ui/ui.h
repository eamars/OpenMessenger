#ifndef UI_H_
#define UI_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "knob.h"

// The counts gate 1's test screen shows (ADR-001): the knob's detents, the clicks and Backs, the last event
typedef struct {
    int32_t turns;          // clockwise detents less counter-clockwise ones
    uint32_t clicks;
    uint32_t backs;
    knob_event_t last;
    bool any;               // false until the first event
    bool flipped;
    bool test;              // the test screen is shown
    uint32_t hellos_waiting;
    uint32_t idle_after_s;  // "Idle after" (ADR-002), 0 never
    uint8_t clock_level;    // the idle clock's brightness, 1 to 10
} ui_state_t;

/**
 * Start the UI task: it owns the screen, takes the knob's events and the new messages, and draws.
 *
 * @param flipped the panel turned 180 degrees.
 */
esp_err_t ui_start(bool flipped);

/**
 * A new message was stored: its hello plays. The message store's listener (app.c wires them).
 */
void ui_on_message(uint32_t id);

/**
 * Wi-Fi's status changed: the band's mark, the Wi-Fi page and the set-up follow. Wi-Fi's listener (app.c wires them).
 */
void ui_on_wifi(void);

/**
 * What the UI shows now.
 */
void ui_get_state(ui_state_t *state);

/**
 * The knob's events the UI task has handled since the start: a test that injected n waits for this to grow by n.
 */
uint32_t ui_handled(void);

/**
 * Ask the UI task to turn the picture 180 degrees, or back. Not stored.
 */
void ui_request_flip(bool flipped);

/**
 * Show gate 1's test screen (its counts from zero), or leave it for the list.
 */
void ui_request_test(bool on);

/**
 * Go idle now (the clock), as "Idle after" would; not over a hello, the set-up or the test screen. For tests.
 */
void ui_request_idle(void);

/**
 * Set and store "Idle after", as the menu does.
 *
 * @return false when it is not one of the menu's choices (30, 60, 300, 900, 3600 s, or 0 for never).
 */
bool ui_request_idle_after(uint32_t seconds);

/**
 * Run the grey probe (tools/grey_probe.c) in the UI task: grey bars for `seconds`, then the screen as it was.
 */
void ui_request_grey(uint32_t seconds, uint32_t hz, int mode, uint32_t steps);

// true once the probe last asked for has finished
bool ui_grey_finished(void);

/**
 * Run the animation probe (tools/anim_probe.c) in the UI task, the knob given to it; then the screen as it was.
 */
void ui_request_anim(uint32_t seconds, int demo, int dither, uint32_t rate, uint32_t gamma_x100);

// true once the animation probe last asked for has finished
bool ui_anim_finished(void);

/**
 * Set the panel's contrast, 0 to 63 (a probe: not stored; a restart sets 63 again).
 */
void ui_request_contrast(uint8_t level);

#endif  // UI_H_
