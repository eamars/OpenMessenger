/*
    The mini 12864's panel on this board: the driver (components/mini12864, ADR-003) given the pins the controller
    board wires the panel to.
*/
#include "freertos/FreeRTOS.h"

#include "esp_check.h"

#include "app_cfg.h"
#include "board_cfg.h"
#include "display.h"
#include "mini12864_esp_idf.h"

#define TAG "Display"


esp_err_t display_init(const mini12864_settings_t *settings, bool flipped) {
    mini12864_esp_idf_config_t port = {
        .host = DISPLAY_SPI_HOST,
        .sck = DISPLAY_SCK_PIN,
        .mosi = DISPLAY_MOSI_PIN,
        .cs = DISPLAY_CS_PIN,
        .a0 = DISPLAY_A0_PIN,
        .reset = DISPLAY_RESET_PIN,
        .clock_hz = 0,
        .task_priority = DISPLAY_TASK_PRIORITY,
        .task_core = tskNO_AFFINITY,
    };
    ESP_RETURN_ON_ERROR(mini12864_esp_idf_init(&port), TAG, "the driver's port");
    ESP_RETURN_ON_FALSE(mini12864_init(settings, flipped), ESP_ERR_NO_MEM, TAG, "the driver");
    return ESP_OK;
}
