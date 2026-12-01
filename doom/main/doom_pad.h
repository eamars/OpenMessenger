#ifndef DOOM_PAD_H_
#define DOOM_PAD_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/*
 * The Xbox Wireless Controller (model 1914) over Bluetooth LE (ADR-007). Doom pairs with the first gamepad that asks,
 * keeps the newest pairing in NVS, and finds it again at every start. Its report is read on the HID host's task; the
 * game's task turns it into Doom's keys and turning at each tic, so the engine is touched from its own task only.
 */

typedef enum {
    DOOM_PAD_OFF,           // Bluetooth did not start
    DOOM_PAD_LOOKING,       // scanning for the controller it knows, or one asking to pair
    DOOM_PAD_CONNECTING,    // connecting, pairing and reading its services
    DOOM_PAD_CONNECTED,     // its reports arrive
} doom_pad_state_t;

typedef struct {
    doom_pad_state_t state;
    char name[32];              // the controller's name, "" before one connected
    uint8_t addr[6];            // its address, most significant byte first
    uint32_t interval_us;       // the connection's interval: how often it can report
    int battery;                // per cent, -1 until it says
    int bonded;                 // pairings kept in NVS
    uint32_t reports;           // reports read since the start
    uint32_t ignored;           // reports of another length or id than the controller's
    uint8_t last[16];           // the last report as sent
    int lx, ly, rx, ry;         // its sticks, -32768 to 32767, up and right positive
    int lt, rt;                 // its triggers, 0 to 1023
    int hat;                    // the D-pad: 0 none, 1 up, then clockwise to 8 up-left
    uint32_t buttons;           // DOOM_PAD_BUTTON_ bits
    int turn;                   // the last tic's turn from the right stick, as the mouse's dx
    int move;                   // the last tic's walk from the left stick, as the mouse's dy (forward positive)
} doom_pad_status_t;

#define DOOM_PAD_BUTTON_A (1u << 0)
#define DOOM_PAD_BUTTON_B (1u << 1)
#define DOOM_PAD_BUTTON_X (1u << 2)
#define DOOM_PAD_BUTTON_Y (1u << 3)
#define DOOM_PAD_BUTTON_LB (1u << 4)
#define DOOM_PAD_BUTTON_RB (1u << 5)
#define DOOM_PAD_BUTTON_VIEW (1u << 6)
#define DOOM_PAD_BUTTON_MENU (1u << 7)
#define DOOM_PAD_BUTTON_XBOX (1u << 8)
#define DOOM_PAD_BUTTON_LS (1u << 9)
#define DOOM_PAD_BUTTON_RS (1u << 10)
#define DOOM_PAD_BUTTON_SHARE (1u << 11)

// An advertiser the scan heard, for `pad seen`
#define DOOM_PAD_SEEN_MAX 8

typedef struct {
    uint8_t addr[6];            // least significant byte first, as NimBLE keeps it
    uint8_t addr_type;
    uint8_t event_types;        // bit n: an advertising report of type n heard (0 ADV_IND, 1 DIR_IND, 4 SCAN_RSP)
    int8_t rssi;
    bool hid;                   // it said it is a gamepad: its appearance, the HID service, or a name of "Xbox..."
    uint16_t appearance;
    uint32_t count;             // reports heard; 0 is an empty row
    char name[24];
} doom_pad_seen_t;

/**
 * What the scan has heard: up to DOOM_PAD_SEEN_MAX advertisers. Returns how many rows were copied.
 */
int doom_pad_seen_list(doom_pad_seen_t *out, int max);

/**
 * Start Bluetooth and look for the controller. Doom plays on without it when Bluetooth does not start.
 */
esp_err_t doom_pad_start(void);

/**
 * At each of the game's tics, on its task: the controller's changes as Doom's key events and the right stick's turn;
 * every key let go when the controller is lost; "Controller connected" and "Controller lost" as Doom's messages.
 */
void doom_pad_tic(void);

void doom_pad_status(doom_pad_status_t *status);

/**
 * Every pairing dropped and the controller let go, for tests: it pairs again when its pair button is held.
 */
void doom_pad_forget(void);

/**
 * While on, each key the controller presses or lets go is printed (`@padkey down|up <code>`), for `rc_run.py pad`.
 */
void doom_pad_watch(bool on);

#endif  // DOOM_PAD_H_
