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
 * Run a driver's demo (tools/grey_demo.c) in the UI task, the knob given to it; then the screen drawn again.
 *
 * @param demo a grey_demo_t.
 */
void ui_request_demo(uint32_t seconds, int demo, bool still, uint32_t rate);

// true once the demo last asked for has finished
bool ui_demo_finished(void);

/**
 * Set the driver's contrast (0 to 63) or gamma (in hundredths), -1 to leave one as it is; not stored (the menu's
 * Display stores them). The screen is drawn again with them.
 */
void ui_request_display(int contrast, int gamma_x100);

#endif  // UI_H_
