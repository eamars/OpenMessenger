/*
    Doom's saved games (ADR-004) in the raw `doomsave` partition: PrBoom's 8 slots, 192 KB each (vanilla Doom's own
    save buffer is 180 KB). A slot is its header, then the save as PrBoom writes it. Written in order: the slot's
    sectors erased, the save, then the header last, so a power cut part way leaves no header and the slot reads as
    empty, never as a broken save. PrBoom's M_WriteFile and M_ReadFile (m_misc.c) and its menu's list
    (M_ReadSaveStrings) come here for a name ending in "<slot>.dsg".
*/
#include <stdbool.h>
#include <string.h>

#include "esp_log.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"

#include "doom_engine.h"
#include "doomtype.h"
#include "z_zone.h"

#define TAG "DoomSave"

#define DOOM_SAVE_SUBTYPE 0x42
#define DOOM_SAVE_SLOTS 8
#define DOOM_SAVE_SLOT_SIZE 0x30000
#define DOOM_SAVE_SECTOR 4096
#define DOOM_SAVE_MAGIC "OMS1"

typedef struct {
    char magic[4];
    uint32_t length;    // the save's bytes after the header
    uint32_t crc;       // their CRC-32
    uint32_t reserved;
} doom_save_header_t;


static const esp_partition_t *doom_save_partition(void) {
    static const esp_partition_t *partition;
    if (partition == NULL) {
        partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, DOOM_SAVE_SUBTYPE, "doomsave");
    }
    return partition;
}


// The slot a save's name says: "<base>/<name><slot>.dsg"; -1 for any other name
int I_SaveSlot(const char *name) {
    const char *dot = strstr(name, ".dsg");
    if (dot == NULL || dot == name || dot[-1] < '0' || dot[-1] > '9') {
        return -1;
    }
    int slot = dot[-1] - '0';
    return slot < DOOM_SAVE_SLOTS ? slot : -1;
}


static bool doom_save_header(int slot, doom_save_header_t *header) {
    const esp_partition_t *part = doom_save_partition();
    if (part == NULL || slot < 0 || slot >= DOOM_SAVE_SLOTS ||
        esp_partition_read(part, (size_t) slot * DOOM_SAVE_SLOT_SIZE, header, sizeof(*header)) != ESP_OK) {
        return false;
    }
    return memcmp(header->magic, DOOM_SAVE_MAGIC, 4) == 0 &&
           header->length <= DOOM_SAVE_SLOT_SIZE - sizeof(*header);
}


boolean I_SaveWrite(int slot, const void *data, size_t length) {
    const esp_partition_t *part = doom_save_partition();
    if (part == NULL || slot < 0 || slot >= DOOM_SAVE_SLOTS) {
        ESP_LOGE(TAG, "No slot %d", slot);
        return false;
    }
    if (length > DOOM_SAVE_SLOT_SIZE - sizeof(doom_save_header_t)) {
        ESP_LOGE(TAG, "A save of %u bytes is more than a slot holds", (unsigned) length);
        return false;
    }
    size_t at = (size_t) slot * DOOM_SAVE_SLOT_SIZE;
    size_t used = (sizeof(doom_save_header_t) + length + DOOM_SAVE_SECTOR - 1) / DOOM_SAVE_SECTOR * DOOM_SAVE_SECTOR;
    doom_save_header_t header = {.length = length, .crc = esp_rom_crc32_le(0, data, length)};
    memcpy(header.magic, DOOM_SAVE_MAGIC, sizeof(header.magic));
    esp_err_t err = esp_partition_erase_range(part, at, used);
    if (err == ESP_OK) {
        err = esp_partition_write(part, at + sizeof(header), data, length);
    }
    if (err == ESP_OK) {
        err = esp_partition_write(part, at, &header, sizeof(header));
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Slot %d not written: %s", slot, esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(TAG, "Slot %d: %u bytes", slot, (unsigned) length);
    return true;
}


int I_SaveRead(int slot, byte **buffer) {
    doom_save_header_t header;
    if (!doom_save_header(slot, &header)) {
        return -1;
    }
    byte *data = Z_Malloc(header.length, PU_STATIC, 0);
    if (esp_partition_read(doom_save_partition(), (size_t) slot * DOOM_SAVE_SLOT_SIZE + sizeof(header), data,
                           header.length) != ESP_OK ||
        esp_rom_crc32_le(0, data, header.length) != header.crc) {
        ESP_LOGE(TAG, "Slot %d fails its CRC", slot);
        Z_Free(data);
        return -1;
    }
    *buffer = data;
    return (int) header.length;
}


boolean I_SaveDescription(int slot, char *out, size_t size) {
    doom_save_header_t header;
    if (!doom_save_header(slot, &header) || header.length < size) {
        return false;
    }
    return esp_partition_read(doom_save_partition(), (size_t) slot * DOOM_SAVE_SLOT_SIZE + sizeof(header), out,
                              size) == ESP_OK;
}
