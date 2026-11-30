# The board's bring-up (ADR-004): the pins, the motors held off, the WS2812 chain, the knob and Back, and the panel on
# its pins. Shared by both firmwares on the unit, the pager (main/) and Doom (doom/), so both hold the motors off by
# the same code before anything else
idf_component_register(
    SRCS board.c display.c knob.c
    INCLUDE_DIRS include
    REQUIRES esp_driver_gpio esp_driver_spi esp_timer mini12864
    PRIV_REQUIRES freertos)
