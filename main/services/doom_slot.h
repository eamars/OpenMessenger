#ifndef DOOM_SLOT_H_
#define DOOM_SLOT_H_

#include <stdbool.h>

#include "esp_err.h"

/*
 * Doom's firmware in the unit's second app slot (ADR-004). The pager is the default boot: Doom makes it the next boot
 * again as its first act, so any restart from Doom comes back here.
 */

// The name Doom's firmware is built under (doom/CMakeLists.txt's project), how the slot is told apart from anything else
#define DOOM_SLOT_PROJECT "OpenMessengerDoom"

/**
 * Whether the second slot holds Doom's firmware: a valid app image built as DOOM_SLOT_PROJECT.
 */
bool doom_slot_installed(void);

/**
 * Doom as the next boot, then a restart into it. Returns only when it cannot: the slot holds no Doom, or the boot
 * choice could not be written.
 */
esp_err_t doom_slot_start(void);

#endif  // DOOM_SLOT_H_
