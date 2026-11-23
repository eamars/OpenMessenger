#ifndef BOARD_CFG_H_
#define BOARD_CFG_H_

/*
 * The board: a Waveshare ESP32-S3-Pico in the Pico socket of the OpenTrickler controller board (Raspberry Pi Pico
 * Motor Expansion Board V2), with the mini 12864 on EXP1 and EXP2 as on an OpenTrickler.
 *
 * The ESP32-S3-Pico has the Pico's footprint, but its GPIO numbers are not the Pico's: each pin below is named by the
 * Pico GP the controller board wires it to (OpenTrickler's targets/raspberrypi_pico_w_config.h), then the ESP32-S3
 * GPIO found at that header pin (Waveshare's pinout). docs/technical_brief.md has the whole table.
 */

#include "driver/gpio.h"
#include "driver/spi_master.h"

// The mini 12864's panel (UC1701) on SPI
#define DISPLAY_SPI_HOST    SPI2_HOST
#define DISPLAY_SCK_PIN     GPIO_NUM_1      // GP18, header pin 24
#define DISPLAY_MOSI_PIN    GPIO_NUM_2      // GP19, header pin 25
#define DISPLAY_CS_PIN      GPIO_NUM_41     // GP17, header pin 22
#define DISPLAY_A0_PIN      GPIO_NUM_4      // GP20, header pin 26
#define DISPLAY_RESET_PIN   GPIO_NUM_5      // GP21, header pin 27

// The knob and the buttons
#define KNOB_EN1_PIN        GPIO_NUM_40     // GP15, header pin 20
#define KNOB_EN2_PIN        GPIO_NUM_39     // GP14, header pin 19
#define KNOB_CLICK_PIN      GPIO_NUM_6      // GP22, header pin 29
#define BACK_BUTTON_PIN     GPIO_NUM_37     // GP12, header pin 16 (the 12864's reset button)

// The WS2812 chain through the board's 5 V level shifter: the 12864's backlight and the knob's two LEDs. With it
// dark the panel cannot be read
#define NEOPIXEL_PIN        GPIO_NUM_38     // GP13, header pin 17

// The board's EEPROM (CAT24C256). Not used: messages are kept in the ESP32's own flash (ADR-001)
#define EEPROM_SDA_PIN      GPIO_NUM_35     // GP10, header pin 14
#define EEPROM_SCL_PIN      GPIO_NUM_36     // GP11, header pin 15

// The two TMC2209 drivers' enable lines (active low). Nothing here turns a motor, so both are held high: disabled
#define MOTOR_COARSE_EN_PIN GPIO_NUM_17     // GP6, header pin 9
#define MOTOR_FINE_EN_PIN   GPIO_NUM_34     // GP9, header pin 12

#endif  // BOARD_CFG_H_
