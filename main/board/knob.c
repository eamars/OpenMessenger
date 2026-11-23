/*
    The mini 12864's knob, its click and the Back button (the panel's reset button), ported from the OpenTrickler
    firmware's src/mini_12864_module.cpp: the quadrature's state machine, a detent every four edges, the click taken
    as it goes down with both edges read for the debounce. All three are pulled up and active low.
*/
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_timer.h"

#include "board_cfg.h"
#include "knob.h"

#define TAG "Knob"

// A change of the click within this of the last one is its bounce (OpenTrickler's)
#define KNOB_CLICK_DEBOUNCE_US 20000
// Back has a longer one, as OpenTrickler's reset button: it is a cheaper switch
#define KNOB_BACK_DEBOUNCE_US 250000

static QueueHandle_t knob_queue;
static volatile uint32_t knob_dropped_count;


// The queue's items are uint32_t: the UI's queue carries the knob's events and other news
static void knob_send_from_isr(knob_event_t event, BaseType_t *woken) {
    uint32_t item = (uint32_t) event;
    if (xQueueSendFromISR(knob_queue, &item, woken) != pdTRUE) {
        knob_dropped_count += 1;
    }
}


// The quadrature: four states, a count up or down each edge, a detent at four
static void knob_turn_isr(void *arg) {
    static uint8_t state = 2;
    static int8_t count = 0;
    bool en1 = gpio_get_level(KNOB_EN1_PIN);
    bool en2 = gpio_get_level(KNOB_EN2_PIN);

    switch (state) {
        case 0:
            if (en1) {
                count += 1;
                state = 1;
            }
            else if (en2) {
                count -= 1;
                state = 3;
            }
            break;
        case 1:
            if (!en1) {
                count -= 1;
                state = 0;
            }
            else if (en2) {
                count += 1;
                state = 2;
            }
            break;
        case 2:
            if (!en1) {
                count += 1;
                state = 3;
            }
            else if (!en2) {
                count -= 1;
                state = 1;
            }
            break;
        case 3:
            if (!en1) {
                count += 1;
                state = 0;
            }
            else if (en2) {
                count -= 1;
                state = 2;
            }
            break;
        default:
            break;
    }

    BaseType_t woken = pdFALSE;
    if (count >= 4) {
        count = 0;
        knob_send_from_isr(KNOB_CW, &woken);
    }
    else if (count <= -4) {
        count = 0;
        knob_send_from_isr(KNOB_CCW, &woken);
    }
    if (woken) {
        portYIELD_FROM_ISR();
    }
}


// The click: its state changes only on an edge whose level differs from it, outside the bounce of the last change
static void knob_click_isr(void *arg) {
    static bool down = false;
    static int64_t changed_us = 0;
    int64_t now_us = esp_timer_get_time();
    bool pressed = !gpio_get_level(KNOB_CLICK_PIN);
    if (pressed == down || now_us - changed_us < KNOB_CLICK_DEBOUNCE_US) {
        return;
    }
    down = pressed;
    changed_us = now_us;
    if (pressed) {
        BaseType_t woken = pdFALSE;
        knob_send_from_isr(KNOB_CLICK, &woken);
        if (woken) {
            portYIELD_FROM_ISR();
        }
    }
}


static void knob_back_isr(void *arg) {
    static int64_t last_us = -KNOB_BACK_DEBOUNCE_US;
    int64_t now_us = esp_timer_get_time();
    if (now_us - last_us > KNOB_BACK_DEBOUNCE_US) {
        BaseType_t woken = pdFALSE;
        knob_send_from_isr(KNOB_BACK, &woken);
        if (woken) {
            portYIELD_FROM_ISR();
        }
    }
    last_us = now_us;
}


esp_err_t knob_init(QueueHandle_t queue) {
    knob_queue = queue;
    gpio_config_t turn = {
        .pin_bit_mask = (1ULL << KNOB_EN1_PIN) | (1ULL << KNOB_EN2_PIN) | (1ULL << KNOB_CLICK_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&turn), TAG, "knob pins");
    gpio_config_t back = {
        .pin_bit_mask = 1ULL << BACK_BUTTON_PIN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&back), TAG, "Back pin");

    ESP_RETURN_ON_ERROR(gpio_install_isr_service(0), TAG, "ISR service");
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(KNOB_EN1_PIN, knob_turn_isr, NULL), TAG, "EN1");
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(KNOB_EN2_PIN, knob_turn_isr, NULL), TAG, "EN2");
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(KNOB_CLICK_PIN, knob_click_isr, NULL), TAG, "click");
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(BACK_BUTTON_PIN, knob_back_isr, NULL), TAG, "Back");
    return ESP_OK;
}


bool knob_inject(knob_event_t event) {
    uint32_t item = (uint32_t) event;
    if (xQueueSend(knob_queue, &item, 0) != pdTRUE) {
        knob_dropped_count += 1;
        return false;
    }
    return true;
}


void knob_levels(int *en1, int *en2, int *click, int *back) {
    *en1 = gpio_get_level(KNOB_EN1_PIN);
    *en2 = gpio_get_level(KNOB_EN2_PIN);
    *click = gpio_get_level(KNOB_CLICK_PIN);
    *back = gpio_get_level(BACK_BUTTON_PIN);
}


uint32_t knob_dropped(void) {
    return knob_dropped_count;
}


const char *knob_event_name(knob_event_t event) {
    switch (event) {
        case KNOB_CW:
            return "cw";
        case KNOB_CCW:
            return "ccw";
        case KNOB_CLICK:
            return "click";
        case KNOB_BACK:
            return "back";
        default:
            return "?";
    }
}
