#ifndef DISPLAY_SETTINGS_H_
#define DISPLAY_SETTINGS_H_

#include "esp_err.h"

#include "mini12864.h"

/*
 * The panel's calibration (ADR-003): the driver's contrast and gamma, set on its calibration page (the menu's
 * Display), one struct in the NVS namespace "display" with a CRC (AGENTS.md). Its layout is the stored format: a
 * change of it resets the calibration on every unit, said so in the ADR first.
 */

/**
 * The stored calibration, or the driver's defaults when none is stored or it fails its CRC. After NVS is up.
 */
void display_settings_load(mini12864_settings_t *settings);

esp_err_t display_settings_save(const mini12864_settings_t *settings);

#endif  // DISPLAY_SETTINGS_H_
