#ifndef MINI12864_ESP_IDF_H_
#define MINI12864_ESP_IDF_H_

/*
 * The driver's port for ESP-IDF: the panel on an SPI bus of its own, sent by DMA, A0 set for each transaction by
 * the driver's pre-transaction callback, CS by the SPI peripheral; the refresh in a task of its own, woken by an
 * esp_timer MINI12864_REFRESH_HZ times a second.
 *
 * Call mini12864_esp_idf_init() with the app's pins, then mini12864_init().
 */

#include "freertos/FreeRTOS.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    spi_host_device_t host;     // a bus the panel has to itself
    gpio_num_t sck;
    gpio_num_t mosi;
    gpio_num_t cs;
    gpio_num_t a0;              // command (low) or data (high)
    gpio_num_t reset;
    int clock_hz;               // 0 for 4 MHz, OpenTrickler's rate
    int task_priority;          // the refresh's: above whatever draws, so a frame is never late for drawing
    int task_core;              // tskNO_AFFINITY for either
} mini12864_esp_idf_config_t;

/**
 * The bus, the pins and the refresh's task (started by mini12864_init()).
 */
esp_err_t mini12864_esp_idf_init(const mini12864_esp_idf_config_t *config);

#ifdef __cplusplus
}
#endif

#endif  // MINI12864_ESP_IDF_H_
