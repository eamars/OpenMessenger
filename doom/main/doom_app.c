/*
    Doom's firmware (ADR-004), in the unit's second app slot beside the pager. The board made safe, the pager made
    the next boot again, the panel as calibrated, the console, then PrBoom alone on core 1.
*/
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "nvs_flash.h"

#include "board.h"
#include "display.h"
#include "display_settings.h"
#include "doom_cfg.h"
#include "doom_console.h"
#include "doom_pad.h"
#include "doom_port.h"
#include "doom_video.h"

#define TAG "Doom"


// The pager as the next boot, whatever happens here: a quit, a crash, the watchdog or a power cut all go back to it.
// Written only when the boot choice is not already the pager, so a start does not wear the flash
static void doom_app_return_to_pager(void) {
    const esp_partition_t *pager = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0,
                                                            NULL);
    if (pager == NULL) {
        ESP_LOGE(TAG, "No pager's slot in the partition table");
        return;
    }
    const esp_partition_t *next = esp_ota_get_boot_partition();
    if (next != NULL && next->address == pager->address) {
        return;
    }
    esp_err_t err = esp_ota_set_boot_partition(pager);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "The pager as the next boot: %s", esp_err_to_name(err));
    }
}


// The panel's calibration is the pager's (NVS namespace "display"). NVS is only read here: when it cannot start, the
// driver's defaults are used and the pager's NVS is left as it is, never erased from Doom
static void doom_app_display(void) {
    mini12864_settings_t settings;
    if (nvs_flash_init() == ESP_OK) {
        display_settings_load(&settings);
    }
    else {
        ESP_LOGW(TAG, "NVS not readable: the panel's default calibration");
        settings = (mini12864_settings_t) {.contrast = MINI12864_DEFAULT_CONTRAST,
                                           .gamma_x100 = MINI12864_DEFAULT_GAMMA};
    }
    ESP_ERROR_CHECK(display_init(&settings, false, DOOM_DISPLAY_TASK_PRIORITY));
}


// Doom's stack in internal RAM, reserved when the firmware is linked: Bluetooth (ADR-007) takes what internal RAM is
// left at the start, and leaves no block this large
static StackType_t doom_app_stack[DOOM_TASK_STACK];
static StaticTask_t doom_app_tcb;


static void doom_app_task(void *arg) {
    doom_port_run();
}


void app_main(void) {
    // First: the board's motor drivers off, before anything else can run
    board_hold_motors_off();
    // Doom's first act of its own: the pager is the next boot again
    doom_app_return_to_pager();

    const esp_app_desc_t *app = esp_app_get_description();
    ESP_LOGI(TAG, "Open Messenger's Doom %s", app->version);

    ESP_ERROR_CHECK(board_leds_init());
    ESP_ERROR_CHECK(board_leds_set(DOOM_BACKLIGHT_COLOUR, DOOM_KNOB_LED_COLOUR, DOOM_KNOB_LED_COLOUR));
    doom_app_display();
    ESP_ERROR_CHECK(doom_video_init() ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(doom_console_start());
    ESP_ERROR_CHECK(doom_port_init());
    ESP_LOGI(TAG, "Started: internal RAM free %u, PSRAM free %u",
             (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned) heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    xTaskCreateStaticPinnedToCore(doom_app_task, "doom", DOOM_TASK_STACK, NULL, DOOM_TASK_PRIORITY, doom_app_stack,
                                  &doom_app_tcb, DOOM_TASK_CORE);
    // The controller (ADR-007): Bluetooth takes what internal RAM is left. Without it, Doom plays on by the knob and
    // the console
    esp_err_t pad = doom_pad_start();
    if (pad != ESP_OK) {
        ESP_LOGE(TAG, "No controller: %s", esp_err_to_name(pad));
    }
    ESP_LOGI(TAG, "With the controller: internal RAM free %u, its largest block %u",
             (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}
