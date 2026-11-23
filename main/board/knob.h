#ifndef KNOB_H_
#define KNOB_H_

#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "esp_err.h"

// What the knob and Back give: a detent each way, the knob's click, the Back button
typedef enum {
    KNOB_CW = 0,
    KNOB_CCW,
    KNOB_CLICK,
    KNOB_BACK,
} knob_event_t;

/**
 * Set up the knob, its click and Back, each by its interrupt, into a queue of knob_event_t.
 *
 * @param queue the queue the events go to, items of uint32_t (a knob_event_t each); a full queue drops the
 *        event and counts it.
 * @return ESP_OK, or the GPIO driver's error.
 */
esp_err_t knob_init(QueueHandle_t queue);

/**
 * An event as if the knob gave it, for the console's `press`.
 *
 * @return false when the queue had no room.
 */
bool knob_inject(knob_event_t event);

/**
 * The events dropped because the queue was full, since the start.
 */
uint32_t knob_dropped(void);

/**
 * The four inputs' levels as they are now, 1 high (at rest: all pulled up), for the console's `pins`.
 */
void knob_levels(int *en1, int *en2, int *click, int *back);

/**
 * The name of an event, for logs and the console ("cw", "ccw", "click", "back").
 */
const char *knob_event_name(knob_event_t event);

#endif  // KNOB_H_
