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

// Where the screen comes from (the UI's frame, wired by app.c: a service includes nothing from ui/): the frame's
// rows, 1 ink, what it shows in words, and whether the glass shows it bright (1 dark) or negative (1 lit)
typedef void (*api_screen_source_t)(uint8_t *rows, char *what, bool *bright);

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
