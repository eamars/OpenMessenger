# Technical brief

What the Open Messenger is built from and how it is wired. Facts here are checked against the sources named beside them; what is not yet checked on a unit says so.

## The parts

| Part | What it is | Source |
|---|---|---|
| Controller | Waveshare ESP32-S3-Pico: ESP32-S3R2 (dual core, 2 MB quad PSRAM in the package, 512 KB SRAM), 16 MB flash (W25Q128JVSIQ), a WS2812 on GPIO21, BOOT on GPIO0, a USB-C port through a CH334 hub and a CH343 USB-to-UART | [Waveshare docs](https://docs.waveshare.com/ESP32-S3-Pico) |
| Carrier | The OpenTrickler controller board (Raspberry Pi Pico Motor Expansion Board V2), the ESP32-S3-Pico in its Pico socket. Powered from USB-C at 12 V or more; the Pico's VSYS gets 5 V from it | `C:\workspace\RaspberryPi-Pico-Motor-Expansion-Board` README |
| Display | The mini 12864 on EXP1 and EXP2, as on an OpenTrickler: 128 x 64 pixels, one bit, a UC1701 on SPI, a negative STN glass lit by WS2812 LEDs (the backlight and the knob's two), a rotary encoder with a click, and a reset button | OpenTrickler firmware, `src/display.c`, `src/mini_12864_module.cpp`, `src/neopixel_led.c` |

## The pin map

The ESP32-S3-Pico has the Raspberry Pi Pico's footprint, but not its GPIO numbers. The controller board wires its parts to header pins by the Pico's GP names (OpenTrickler's `targets/raspberrypi_pico_w_config.h`). The ESP32-S3 GPIO at each header pin is from Waveshare's pinout picture (the docs' "Pinout Definition"), and agrees with the GP-to-GPIO list in Waveshare's MicroPython demo.

| Use | Board net | Pico GP | Header pin | ESP32-S3 GPIO |
|---|---|---|---|---|
| Display SCK | SPI0_SCK | GP18 | 24 | 1 |
| Display MOSI | SPI0_MOSI | GP19 | 25 | 2 |
| Display CS | SPI0_CS0 | GP17 | 22 | 41 |
| Display A0 (command / data) | LCD_A0 | GP20 | 26 | 4 |
| Display reset | LCD_RST | GP21 | 27 | 5 |
| SD card MISO (not used) | SPI0_MISO | GP16 | 21 | 42 |
| Knob EN1 | BTN_EN1 | GP15 | 20 | 40 |
| Knob EN2 | BTN_EN2 | GP14 | 19 | 39 |
| Knob click | BTN_ENC | GP22 | 29 | 6 |
| Back (the 12864's reset button) | BTN_RST | GP12 | 16 | 37 |
| WS2812 chain (backlight, knob LEDs) | NEOPIXEL | GP13 | 17 | 38 |
| EEPROM SDA (not used) | EEPROM_SDA | GP10 | 14 | 35 |
| EEPROM SCL (not used) | EEPROM_SCL | GP11 | 15 | 36 |
| Coarse motor enable (held off) | M1_EN | GP6 | 9 | 17 |
| Fine motor enable (held off) | M2_EN | GP9 | 12 | 34 |

The firmware's copy is `main/board/board_cfg.h`.

Things to keep in mind:
- **GPIO33 to 37 are free.** Waveshare's docs say they are taken by octal PSRAM, but the R2's PSRAM is quad and their own demos use them as header pins. `sdkconfig.defaults.esp32s3` sets quad PSRAM; the unit boots with it and its 2 MB pass the memory test (2026-11-23).
- **Header pin 35 is GPIO10 here, ADC_VREF on a Pico.** Whatever the board wires to ADC_VREF meets a GPIO: the firmware leaves GPIO10 as an input. Not yet checked against the board's schematic.
- **The motor drivers' enable lines are active low.** Nothing in this product turns a motor, so the firmware holds both high from its first line.
- **The backlight is a WS2812.** With the chain dark the panel cannot be read, so the LEDs are driven from the start.
- **USB:** the one USB-C gives two COM ports through the CH334 hub (checked 2026-11-23): the CH343 (1A86:55D3), on UART0 (GPIO43, 44), which is the console; and the ESP32-S3's own USB Serial/JTAG (303A:1001), which flashes the unit. ESP-IDF sends the log there too by default (its secondary console), not checked; the console reads only the CH343.
- GPIO0 (BOOT), GPIO3, GPIO45 and GPIO46 are strapping pins; none is used.

## The display

Taken from the OpenTrickler firmware, which drives the same panel on the same board:
- UC1701, written only (no read back), SPI mode 0, 4 MHz, sent by DMA. The start-up sequence is in OpenTrickler's `src/display.c`: reset, bias 1/9, booster 4x, regulator ratio 0x23; rows and columns flipped by `0xa0 0xc8` (upright) or `0xa1 0xc0` (turned).
- The panel's memory is 8 pages of 128 bytes; a page is sent only when it changed.
- Negative glass: a lit pixel shows light on a dark ground. The whole UI is shown bright, ink dark on the lit glass (ADR-001); the idle clock negative (ADR-002). Since ADR-003 the driver (`components/mini12864`) works out what to light from a picture as the eye sees it, so the panel's own inversion (`0xa7`) is not used.
- Grey (ADR-003): the glass is slow and shows the average of what it is shown. The driver sends 7 frames a cycle, 60 a second, each pixel lit in 0 to 7 of them. The contrast (61 of 63) and a tone curve (gamma 1.6) were calibrated on one unit; each unit can be calibrated from the menu's Display.
- The knob gives quadrature on EN1 and EN2 with pull-ups; its click and the reset button are active low with pull-ups.
