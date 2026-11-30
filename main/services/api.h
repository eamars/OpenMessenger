#ifndef API_H_
#define API_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/*
 * The HTTP API agents page the owner with (ADR-001, gate 3), on port 80 of om-<id>.local:
 *   GET  /api/v1            what the unit is and how to use it, in JSON
 *   POST /api/v1/messages   {"from": ..., "text": ...} -> 201 {"id": n}, or 400 {"error": <why>}
 *   GET  /api/v1/messages   the messages kept, newest first
 *   GET  /api/v1/screen     the screen as a PNG, as the owner sees it
 */

// Where the screen comes from (the UI's frame, wired by app.c: a service includes nothing from ui/): the picture, a
// byte a pixel from 0 (ink, black) to 255 (the glass), what it shows in words, and whether the glass shows it bright
// or negative (ink lit); it returns true when the picture has grey
typedef bool (*api_screen_source_t)(uint8_t *pixels, char *what, bool *bright);

/**
 * Start the server on port 80. After the network's stack is up (wifi_init()).
 */
esp_err_t api_start(void);

/**
 * The server, for the Wi-Fi set-up to put its own endpoints on (a pointer to its httpd_handle_t, as protocomm takes
 * it): the provisioning's SoftAP would otherwise start a second server on port 80, which fails.
 */
void *api_server_handle(void);

void api_set_screen_source(api_screen_source_t source);

#endif  // API_H_
