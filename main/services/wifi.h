#ifndef WIFI_H_
#define WIFI_H_

#include <stdbool.h>

#include "esp_err.h"

/*
 * Wi-Fi (ADR-001, gate 3): set up with the ESP SoftAP Prov app, as the Open Weapon Mount Computer, then a station on
 * the owner's network, joined again whenever it is lost. Always on: a pager has no idle. One task owns the radio;
 * everyone else reads its status and may ask for a new set-up.
 */

typedef enum {
    WIFI_STARTING = 0,
    WIFI_SETUP,             // its own network up, waiting for the app
    WIFI_SETUP_FAILED,      // the app's network could not be joined; waiting for the app again
    WIFI_CONNECTING,
    WIFI_JOINED,            // an address on the owner's network
    WIFI_LOST,              // joined before, joining again
} wifi_state_t;

typedef struct {
    wifi_state_t state;
    char network[33];       // the owner's network, when set up
    char address[16];       // when joined
    char host[24];          // om-<id>.local
    char setup_name[16];    // PROV_<id>
    char pop[9];            // the set-up's proof of possession, new for each set-up
} wifi_status_t;

// Told of every change of status
typedef void (*wifi_listener_t)(void);

/**
 * The unit's names and the status, no radio: before anything reads the status (the UI).
 */
esp_err_t wifi_init(void);

/**
 * Start Wi-Fi: the set-up when no network is stored, else the station. After wifi_init(), NVS and the default event
 * loop, and once the listener can take news.
 */
esp_err_t wifi_start(void);

void wifi_get_status(wifi_status_t *status);

bool wifi_is_joined(void);

/**
 * The joined network's signal, in dBm; 0 when not joined.
 */
int wifi_signal(void);

/**
 * Forget the stored network and start the set-up again.
 */
void wifi_request_setup(void);

/**
 * The HTTP server the set-up puts its endpoints on (api_server_handle()), before wifi_start().
 */
void wifi_set_httpd(void *handle);

void wifi_set_listener(wifi_listener_t listener);

const char *wifi_state_name(wifi_state_t state);

#endif  // WIFI_H_
