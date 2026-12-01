#include "driver/gpio.h"
#include "esp_check.h"
#include "led_strip.h"

#include "board.h"
#include "board_cfg.h"

#define TAG "Board"

// The 12864's chain, in the order its LEDs take their colours (OpenTrickler's src/neopixel_led.c)
#define LED_KNOB1 0
#define LED_KNOB2 1
#define LED_BACKLIGHT 2
#define LED_COUNT 3
// The chain is written as GRB, the knob's LEDs' order; the backlight's WS2812 takes RGB: sent as red in GRB, it showed
// green (ADR-005's probe, ADR-006). Its red and green are swapped as they are written
static const bool board_led_rgb[LED_COUNT] = {[LED_BACKLIGHT] = true};

static led_strip_handle_t board_strip;
static uint32_t board_led_colours[LED_COUNT];


void board_hold_motors_off(void) {
    gpio_config_t enables = {
        .pin_bit_mask = (1ULL << MOTOR_COARSE_EN_PIN) | (1ULL << MOTOR_FINE_EN_PIN),
        .mode = GPIO_MODE_OUTPUT,
    };
    // The level first, then the pins as outputs: they never drive low, not even for an instant
    gpio_set_level(MOTOR_COARSE_EN_PIN, 1);
    gpio_set_level(MOTOR_FINE_EN_PIN, 1);
    ESP_ERROR_CHECK(gpio_config(&enables));
}


esp_err_t board_leds_init(void) {
    led_strip_config_t strip = {
        .strip_gpio_num = NEOPIXEL_PIN,
        .max_leds = LED_COUNT,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    led_strip_rmt_config_t rmt = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
    };
    ESP_RETURN_ON_ERROR(led_strip_new_rmt_device(&strip, &rmt, &board_strip), TAG, "LED chain");
    return ESP_OK;
}


esp_err_t board_leds_set(uint32_t backlight, uint32_t knob1, uint32_t knob2) {
    board_led_colours[LED_BACKLIGHT] = backlight;
    board_led_colours[LED_KNOB1] = knob1;
    board_led_colours[LED_KNOB2] = knob2;
    for (int idx = 0; idx < LED_COUNT; idx += 1) {
        uint32_t colour = board_led_colours[idx];
        uint32_t red = (colour >> 16) & 0xff;
        uint32_t green = (colour >> 8) & 0xff;
        uint32_t blue = colour & 0xff;
        ESP_RETURN_ON_ERROR(led_strip_set_pixel(board_strip, idx, board_led_rgb[idx] ? green : red,
                                                board_led_rgb[idx] ? red : green, blue), TAG, "LED %d", idx);
    }
    return led_strip_refresh(board_strip);
}


void board_leds_get(uint32_t *backlight, uint32_t *knob1, uint32_t *knob2) {
    *backlight = board_led_colours[LED_BACKLIGHT];
    *knob1 = board_led_colours[LED_KNOB1];
    *knob2 = board_led_colours[LED_KNOB2];
}
