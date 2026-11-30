#include <stddef.h>
#include <string.h>

#include "esp_log.h"
#include "esp_rom_crc.h"
#include "nvs.h"

#include "display_settings.h"

#define TAG "DisplaySettings"
#define DISPLAY_SETTINGS_NAMESPACE "display"
#define DISPLAY_SETTINGS_KEY "settings"

// The stored form, fixed apart from the driver's struct, so the driver can change without changing what is stored
typedef struct {
    uint8_t contrast;
    uint8_t reserved;
    uint16_t gamma_x100;
    uint32_t crc;
} display_settings_record_t;


static void display_settings_defaults(mini12864_settings_t *settings) {
    settings->contrast = MINI12864_DEFAULT_CONTRAST;
    settings->gamma_x100 = MINI12864_DEFAULT_GAMMA;
}


static uint32_t display_settings_crc(const display_settings_record_t *record) {
    return esp_rom_crc32_le(0, (const uint8_t *) record, offsetof(display_settings_record_t, crc));
}


void display_settings_load(mini12864_settings_t *settings) {
    display_settings_defaults(settings);
    nvs_handle_t handle;
    if (nvs_open(DISPLAY_SETTINGS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        ESP_LOGI(TAG, "none stored: contrast %u, gamma %u", settings->contrast, settings->gamma_x100);
        return;
    }
    display_settings_record_t record;
    size_t size = sizeof(record);
    esp_err_t err = nvs_get_blob(handle, DISPLAY_SETTINGS_KEY, &record, &size);
    nvs_close(handle);
    if (err != ESP_OK || size != sizeof(record) || record.crc != display_settings_crc(&record) ||
        record.contrast > MINI12864_CONTRAST_MAX || record.gamma_x100 < MINI12864_GAMMA_MIN ||
        record.gamma_x100 > MINI12864_GAMMA_MAX) {
        ESP_LOGW(TAG, "stored calibration not whole (%s, %u bytes): the defaults", esp_err_to_name(err),
                 (unsigned) size);
        return;
    }
    settings->contrast = record.contrast;
    settings->gamma_x100 = record.gamma_x100;
    ESP_LOGI(TAG, "contrast %u, gamma %u", settings->contrast, settings->gamma_x100);
}


esp_err_t display_settings_save(const mini12864_settings_t *settings) {
    display_settings_record_t record = {
        .contrast = settings->contrast,
        .gamma_x100 = settings->gamma_x100,
    };
    record.crc = display_settings_crc(&record);
    nvs_handle_t handle;
    esp_err_t err = nvs_open(DISPLAY_SETTINGS_NAMESPACE, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_blob(handle, DISPLAY_SETTINGS_KEY, &record, sizeof(record));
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
