#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "api.h"
#include "app_cfg.h"
#include "board.h"
#include "clock.h"
#include "console.h"
#include "frame.h"
#include "message_store.h"
#include "ui.h"
#include "wifi.h"

#define TAG "App"


// NVS holds the Wi-Fi's stored network (the provisioning manager's) and the PHY's calibration
static void app_nvs_init(void) {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS full or from another version: erased");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}


// Start-up order and wiring
void app_main(void) {
    // First: the board's motor drivers off, before anything else can run
    board_hold_motors_off();

    const esp_app_desc_t *app = esp_app_get_description();
    ESP_LOGI(TAG, "Open Messenger %s", app->version);

    // The backlight before the panel: a panel drawn in the dark cannot be read, and a dark one tells nothing
    ESP_ERROR_CHECK(board_leds_init());
    ESP_ERROR_CHECK(board_leds_set(APP_BACKLIGHT_COLOUR, APP_KNOB_LED_COLOUR, APP_KNOB_LED_COLOUR));

    app_nvs_init();
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    // The messages and Wi-Fi's status before the UI, which shows them from its first frame; each new message plays
    // its hello
    ESP_ERROR_CHECK(message_store_init());
    ESP_ERROR_CHECK(wifi_init());
    ESP_ERROR_CHECK(ui_start(APP_DISPLAY_FLIPPED));
    message_store_set_listener(ui_on_message);
    ESP_ERROR_CHECK(console_start());

    // The network: the API first, its server shared with the Wi-Fi set-up (one port 80); Wi-Fi tells the UI of each
    // change; the API shows agents the UI's frame
    api_set_screen_source(frame_copy);
    ESP_ERROR_CHECK(api_start());
    wifi_set_httpd(api_server_handle());
    wifi_set_listener(ui_on_wifi);
    ESP_ERROR_CHECK(wifi_start());
    ESP_ERROR_CHECK(clock_start());
    ESP_LOGI(TAG, "Started: internal RAM free %u, least %u", (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned) heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
}
