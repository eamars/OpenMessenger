/*
    Doom's firmware in the second app slot (ADR-004): the pager restarts into it on the owner's word, and Doom sends
    every restart back here.
*/
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_check.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"

#include "doom_slot.h"

#define TAG "DoomSlot"

// Time for the console's and the log's last lines to leave before the restart
#define DOOM_SLOT_RESTART_DELAY_MS 100


static const esp_partition_t *doom_slot_partition(void) {
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
}


bool doom_slot_installed(void) {
    const esp_partition_t *slot = doom_slot_partition();
    esp_app_desc_t app;
    if (slot == NULL || esp_ota_get_partition_description(slot, &app) != ESP_OK) {
        return false;
    }
    return strncmp(app.project_name, DOOM_SLOT_PROJECT, sizeof(app.project_name)) == 0;
}


esp_err_t doom_slot_start(void) {
    ESP_RETURN_ON_FALSE(doom_slot_installed(), ESP_ERR_NOT_FOUND, TAG, "no Doom in the second slot");
    ESP_RETURN_ON_ERROR(esp_ota_set_boot_partition(doom_slot_partition()), TAG, "Doom as the next boot");
    ESP_LOGI(TAG, "Restarting into Doom");
    vTaskDelay(pdMS_TO_TICKS(DOOM_SLOT_RESTART_DELAY_MS));
    esp_restart();
    return ESP_OK;
}
