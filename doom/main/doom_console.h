#ifndef DOOM_CONSOLE_H_
#define DOOM_CONSOLE_H_

#include "esp_err.h"

/*
 * Doom's console on the CH343's UART (ADR-004), as the pager's: a command a line in, '@' lines out. Keys from the PC
 * (`key <down|up> <code>`, tools/doom_keys) and test commands (tools/remote_control/rc_run.py's `doom`).
 */
esp_err_t doom_console_start(void);

#endif  // DOOM_CONSOLE_H_
