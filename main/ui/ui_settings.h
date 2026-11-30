#ifndef UI_SETTINGS_H_
#define UI_SETTINGS_H_

#include <stdint.h>

#include "esp_err.h"

/*
 * The UI's settings (ADR-002), one struct in the NVS namespace "ui" with a CRC (AGENTS.md). Its layout is the stored
 * format: a change of it resets these settings on every unit, said so in the ADR first.
 */

#define UI_SETTINGS_LEVELS 10

typedef struct {
    uint32_t idle_after_s;      // the pager goes idle after this long untouched; 0 never (pages_idle_seconds())
    uint8_t clock_level;        // the idle clock's brightness, 1 to UI_SETTINGS_LEVELS
    uint8_t reserved[3];
} ui_settings_t;

/**
 * Read the stored settings, or the defaults when none are stored or they fail their CRC. After NVS is up.
 */
void ui_settings_load(ui_settings_t *settings);

/**
 * Store them.
 */
esp_err_t ui_settings_save(const ui_settings_t *settings);

#endif  // UI_SETTINGS_H_
