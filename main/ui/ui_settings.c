#include <string.h>

#include "esp_log.h"
#include "esp_rom_crc.h"
#include "nvs.h"

#include "app_cfg.h"
#include "ui_settings.h"

#define TAG "Settings"
#define UI_SETTINGS_NAMESPACE "ui"
#define UI_SETTINGS_KEY "settings"

typedef struct {
    ui_settings_t settings;
    uint32_t crc;
} ui_settings_record_t;


static void ui_settings_defaults(ui_settings_t *settings) {
    memset(settings, 0, sizeof(*settings));
    settings->idle_after_s = APP_IDLE_AFTER_S;
    settings->clock_level = APP_CLOCK_LEVEL;
}


static bool ui_settings_valid(const ui_settings_t *settings) {
    return settings->clock_level >= 1 && settings->clock_level <= UI_SETTINGS_LEVELS;
}


void ui_settings_load(ui_settings_t *settings) {
    ui_settings_defaults(settings);
    nvs_handle_t handle;
    if (nvs_open(UI_SETTINGS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        ESP_LOGI(TAG, "none stored: the defaults");
        return;
    }
    ui_settings_record_t record;
    size_t size = sizeof(record);
    esp_err_t err = nvs_get_blob(handle, UI_SETTINGS_KEY, &record, &size);
    nvs_close(handle);
    if (err != ESP_OK || size != sizeof(record) ||
        record.crc != esp_rom_crc32_le(0, (const uint8_t *) &record.settings, sizeof(record.settings)) ||
        !ui_settings_valid(&record.settings)) {
        ESP_LOGW(TAG, "stored settings not whole (%s, %u bytes): the defaults", esp_err_to_name(err), (unsigned) size);
        return;
    }
    *settings = record.settings;
}


esp_err_t ui_settings_save(const ui_settings_t *settings) {
    ui_settings_record_t record = {.settings = *settings};
    record.crc = esp_rom_crc32_le(0, (const uint8_t *) &record.settings, sizeof(record.settings));
    nvs_handle_t handle;
    esp_err_t err = nvs_open(UI_SETTINGS_NAMESPACE, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_blob(handle, UI_SETTINGS_KEY, &record, sizeof(record));
        if (err == ESP_OK) {
            err = nvs_commit(handle);
        }
        nvs_close(handle);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "not stored: %s", esp_err_to_name(err));
    }
    return err;
}
