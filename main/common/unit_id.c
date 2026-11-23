#include <stdint.h>
#include <stdio.h>

#include "esp_mac.h"

#include "unit_id.h"


void unit_id(char *out) {
    uint8_t mac[6] = {0};
    esp_efuse_mac_get_default(mac);
    snprintf(out, UNIT_ID_SIZE, "%02x%02x", mac[4], mac[5]);
}
