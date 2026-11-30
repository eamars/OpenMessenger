#ifndef BOARD_H_
#define BOARD_H_

#include <stdint.h>

#include "esp_err.h"

/**
 * The controller board made safe: both motor drivers held off. The first thing app_main does.
 */
void board_hold_motors_off(void);

/**
 * The WS2812 chain on the 12864: the backlight and the knob's two LEDs.
 *
 * @return ESP_OK, or the RMT driver's error.
 */
esp_err_t board_leds_init(void);

/**
 * The chain's colours, each 0xRRGGBB.
 *
 * @param backlight the panel's backlight; black leaves the panel unreadable.
 * @param knob1 the knob's first LED.
 * @param knob2 the knob's second LED.
 */
esp_err_t board_leds_set(uint32_t backlight, uint32_t knob1, uint32_t knob2);

/**
 * The colours last set, for the console.
 */
void board_leds_get(uint32_t *backlight, uint32_t *knob1, uint32_t *knob2);

#endif  // BOARD_H_
