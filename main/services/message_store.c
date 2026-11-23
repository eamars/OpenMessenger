/*
    The kept messages (ADR-001). Each slot of the `messages` partition is one 4 KB sector holding one record:

        0   "OMSG" (u32)          16  text length (u16)     24  read mark (u32): all ones unread, zero read
        4   id (u32)              18  from length (u8)      28  four bytes of ones
        8   time (i64)            19  format, 1 (u8)        32  from, then text
                                  20  CRC-32 of bytes 0 to 19, the from and the text

    A new message erases the slot it takes (an empty one, else the oldest's) and is written whole; a cut in the middle
    leaves a record whose CRC fails, read as empty, so only that message is lost. Marking it read clears the read
    mark's bits, which flash does without an erase. Each sector is erased once every MESSAGE_SLOTS messages.
*/
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"

#include "message_store.h"
#include "utf8.h"

#define TAG "Messages"

#define STORE_PARTITION_SUBTYPE 0x40
#define STORE_SECTOR 4096
#define STORE_MAGIC 0x47534d4fu     // "OMSG" read as a little-endian u32
#define STORE_FORMAT 1
#define STORE_HEADER 32
#define STORE_READ_AT 24

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint32_t id;
    int64_t time;
    uint16_t text_len;
    uint8_t from_len;
    uint8_t format;
    uint32_t crc;
    uint32_t read_mark;
    uint32_t spare;
} store_header_t;

_Static_assert(sizeof(store_header_t) == STORE_HEADER, "the record's header is 32 bytes");

static const esp_partition_t *store_partition;
static SemaphoreHandle_t store_lock;
static message_t *store_slots;              // MESSAGE_SLOTS in PSRAM
static bool store_used[MESSAGE_SLOTS];
static uint8_t store_order[MESSAGE_SLOTS];  // slots by id, newest first
static size_t store_count;
static uint32_t store_last_id;
static uint8_t *store_record;               // one sector, to build a record in
static message_listener_t store_listener;


static uint32_t store_crc(const store_header_t *header, const char *from, const char *text) {
    uint32_t crc = esp_rom_crc32_le(0, (const uint8_t *) header, offsetof(store_header_t, crc));
    crc = esp_rom_crc32_le(crc, (const uint8_t *) from, header->from_len);
    return esp_rom_crc32_le(crc, (const uint8_t *) text, header->text_len);
}


// The order newest first, from the slots in use
static void store_sort(void) {
    store_count = 0;
    for (int slot = 0; slot < MESSAGE_SLOTS; slot += 1) {
        if (store_used[slot]) {
            store_order[store_count++] = (uint8_t) slot;
        }
    }
    for (size_t i = 1; i < store_count; i += 1) {
        uint8_t slot = store_order[i];
        size_t j = i;
        while (j > 0 && store_slots[store_order[j - 1]].id < store_slots[slot].id) {
            store_order[j] = store_order[j - 1];
            j -= 1;
        }
        store_order[j] = slot;
    }
}


static bool store_load_slot(int slot) {
    store_header_t header;
    size_t at = (size_t) slot * STORE_SECTOR;
    if (esp_partition_read(store_partition, at, &header, sizeof(header)) != ESP_OK) {
        return false;
    }
    if (header.magic != STORE_MAGIC || header.format != STORE_FORMAT || header.from_len == 0 ||
        header.from_len > MESSAGE_FROM_MAX || header.text_len == 0 || header.text_len > MESSAGE_TEXT_MAX) {
        return false;
    }
    message_t *message = &store_slots[slot];
    if (esp_partition_read(store_partition, at + STORE_HEADER, message->from, header.from_len) != ESP_OK ||
        esp_partition_read(store_partition, at + STORE_HEADER + header.from_len, message->text,
                           header.text_len) != ESP_OK) {
        return false;
    }
    if (store_crc(&header, message->from, message->text) != header.crc) {
        ESP_LOGW(TAG, "slot %d: id %lu fails its CRC, taken as empty", slot, (unsigned long) header.id);
        return false;
    }
    message->id = header.id;
    message->time = header.time;
    message->read = header.read_mark != 0xffffffffu;
    message->from_len = header.from_len;
    message->text_len = header.text_len;
    message->from[header.from_len] = '\0';
    message->text[header.text_len] = '\0';
    return true;
}


esp_err_t message_store_init(void) {
    store_partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, STORE_PARTITION_SUBTYPE, "messages");
    ESP_RETURN_ON_FALSE(store_partition != NULL, ESP_ERR_NOT_FOUND, TAG, "no messages partition");
    ESP_RETURN_ON_FALSE(store_partition->size >= MESSAGE_SLOTS * STORE_SECTOR, ESP_ERR_INVALID_SIZE, TAG,
                        "the messages partition is smaller than %d sectors", MESSAGE_SLOTS);
    store_lock = xSemaphoreCreateMutex();
    store_slots = heap_caps_calloc(MESSAGE_SLOTS, sizeof(message_t), MALLOC_CAP_SPIRAM);
    store_record = heap_caps_malloc(STORE_SECTOR, MALLOC_CAP_SPIRAM);
    ESP_RETURN_ON_FALSE(store_lock && store_slots && store_record, ESP_ERR_NO_MEM, TAG, "memory");
    store_last_id = 0;
    for (int slot = 0; slot < MESSAGE_SLOTS; slot += 1) {
        store_used[slot] = store_load_slot(slot);
        if (store_used[slot] && store_slots[slot].id > store_last_id) {
            store_last_id = store_slots[slot].id;
        }
    }
    store_sort();
    ESP_LOGI(TAG, "%u kept, the last id %lu", (unsigned) store_count, (unsigned long) store_last_id);
    return ESP_OK;
}


// Control characters dropped: all of them from the name, all but the newline from the text
static size_t store_clean(const char *in, size_t len, char *out, size_t max, bool keep_newline) {
    size_t n = 0;
    for (size_t idx = 0; idx < len; idx += 1) {
        unsigned char c = (unsigned char) in[idx];
        if ((c < 0x20 && !(keep_newline && c == '\n')) || c == 0x7f) {
            continue;
        }
        if (n < max) {
            out[n] = (char) c;
        }
        n += 1;
    }
    return n;
}


// The slot a new message takes: an empty one, else the oldest's
static int store_free_slot(void) {
    for (int slot = 0; slot < MESSAGE_SLOTS; slot += 1) {
        if (!store_used[slot]) {
            return slot;
        }
    }
    return store_order[store_count - 1];
}


static size_t store_build(const char *from, size_t from_len, const char *text, size_t text_len, uint32_t id,
                          int64_t time) {
    store_header_t header = {
        .magic = STORE_MAGIC,
        .id = id,
        .time = time,
        .text_len = (uint16_t) text_len,
        .from_len = (uint8_t) from_len,
        .format = STORE_FORMAT,
        .read_mark = 0xffffffffu,
        .spare = 0xffffffffu,
    };
    header.crc = store_crc(&header, from, text);
    memcpy(store_record, &header, sizeof(header));
    memcpy(store_record + STORE_HEADER, from, from_len);
    memcpy(store_record + STORE_HEADER + from_len, text, text_len);
    return STORE_HEADER + from_len + text_len;
}


bool message_store_post(const char *from, size_t from_len, const char *text, size_t text_len, int64_t time,
                        uint32_t *id, char *why, size_t why_len) {
    static char clean_from[MESSAGE_FROM_MAX + 1];
    static char clean_text[MESSAGE_TEXT_MAX + 1];
    xSemaphoreTake(store_lock, portMAX_DELAY);
    size_t f = store_clean(from, from_len, clean_from, MESSAGE_FROM_MAX, false);
    size_t t = store_clean(text, text_len, clean_text, MESSAGE_TEXT_MAX, true);
    const char *refused = NULL;
    if (f == 0) {
        refused = "from is empty: say who is paging, 1 to 32 bytes";
    }
    else if (f > MESSAGE_FROM_MAX) {
        snprintf(why, why_len, "from is %u bytes, %u over the limit of %d: shorten it", (unsigned) f,
                 (unsigned) (f - MESSAGE_FROM_MAX), MESSAGE_FROM_MAX);
        refused = why;
    }
    else if (!utf8_valid(clean_from, f)) {
        refused = "from is not UTF-8";
    }
    else if (t == 0) {
        refused = "text is empty";
    }
    else if (t > MESSAGE_TEXT_MAX) {
        snprintf(why, why_len, "text is %u bytes, %u over the limit of %d: shorten it and post again", (unsigned) t,
                 (unsigned) (t - MESSAGE_TEXT_MAX), MESSAGE_TEXT_MAX);
        refused = why;
    }
    else if (!utf8_valid(clean_text, t)) {
        refused = "text is not UTF-8";
    }
    if (refused != NULL) {
        if (refused != why) {
            snprintf(why, why_len, "%s", refused);
        }
        xSemaphoreGive(store_lock);
        return false;
    }

    int slot = store_free_slot();
    uint32_t new_id = store_last_id + 1;
    size_t size = store_build(clean_from, f, clean_text, t, new_id, time);
    size_t at = (size_t) slot * STORE_SECTOR;
    esp_err_t err = esp_partition_erase_range(store_partition, at, STORE_SECTOR);
    if (err == ESP_OK) {
        err = esp_partition_write(store_partition, at, store_record, size);
    }
    if (err != ESP_OK) {
        snprintf(why, why_len, "the flash refused the write (%s)", esp_err_to_name(err));
        // The slot may be half erased: whatever it held is gone
        store_used[slot] = false;
        store_sort();
        xSemaphoreGive(store_lock);
        return false;
    }
    message_t *message = &store_slots[slot];
    message->id = new_id;
    message->time = time;
    message->read = false;
    message->from_len = (uint8_t) f;
    message->text_len = (uint16_t) t;
    memcpy(message->from, clean_from, f);
    message->from[f] = '\0';
    memcpy(message->text, clean_text, t);
    message->text[t] = '\0';
    store_used[slot] = true;
    store_last_id = new_id;
    store_sort();
    message_listener_t listener = store_listener;
    xSemaphoreGive(store_lock);

    ESP_LOGI(TAG, "%lu from %s, %u bytes, in slot %d", (unsigned long) new_id, clean_from, (unsigned) t, slot);
    *id = new_id;
    if (listener != NULL) {
        listener(new_id);
    }
    return true;
}


size_t message_store_count(void) {
    return store_count;
}


size_t message_store_unread(void) {
    xSemaphoreTake(store_lock, portMAX_DELAY);
    size_t unread = 0;
    for (size_t idx = 0; idx < store_count; idx += 1) {
        unread += store_slots[store_order[idx]].read ? 0 : 1;
    }
    xSemaphoreGive(store_lock);
    return unread;
}


bool message_store_copy(size_t index, message_t *out) {
    xSemaphoreTake(store_lock, portMAX_DELAY);
    bool found = index < store_count;
    if (found) {
        *out = store_slots[store_order[index]];
    }
    xSemaphoreGive(store_lock);
    return found;
}


int message_store_index(uint32_t id) {
    xSemaphoreTake(store_lock, portMAX_DELAY);
    int found = -1;
    for (size_t idx = 0; idx < store_count; idx += 1) {
        if (store_slots[store_order[idx]].id == id) {
            found = (int) idx;
            break;
        }
    }
    xSemaphoreGive(store_lock);
    return found;
}


void message_store_mark_read(uint32_t id) {
    xSemaphoreTake(store_lock, portMAX_DELAY);
    for (size_t idx = 0; idx < store_count; idx += 1) {
        int slot = store_order[idx];
        message_t *message = &store_slots[slot];
        if (message->id != id || message->read) {
            continue;
        }
        uint32_t zero = 0;
        esp_err_t err = esp_partition_write(store_partition, (size_t) slot * STORE_SECTOR + STORE_READ_AT, &zero,
                                            sizeof(zero));
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "%lu: the read mark was not written (%s)", (unsigned long) id, esp_err_to_name(err));
        }
        message->read = true;
        break;
    }
    xSemaphoreGive(store_lock);
}


void message_store_set_listener(message_listener_t listener) {
    store_listener = listener;
}


esp_err_t message_store_clear(void) {
    xSemaphoreTake(store_lock, portMAX_DELAY);
    esp_err_t err = esp_partition_erase_range(store_partition, 0, MESSAGE_SLOTS * STORE_SECTOR);
    memset(store_used, 0, sizeof(store_used));
    store_sort();
    xSemaphoreGive(store_lock);
    return err;
}


esp_err_t message_store_write_torn(const char *from, const char *text) {
    xSemaphoreTake(store_lock, portMAX_DELAY);
    size_t f = strlen(from);
    size_t t = strlen(text);
    f = f > MESSAGE_FROM_MAX ? MESSAGE_FROM_MAX : f;
    t = t > MESSAGE_TEXT_MAX ? MESSAGE_TEXT_MAX : t;
    int slot = store_free_slot();
    size_t size = store_build(from, f, text, t, store_last_id + 1, 0);
    size_t at = (size_t) slot * STORE_SECTOR;
    esp_err_t err = esp_partition_erase_range(store_partition, at, STORE_SECTOR);
    if (err == ESP_OK) {
        err = esp_partition_write(store_partition, at, store_record, STORE_HEADER + (size - STORE_HEADER) / 2);
    }
    ESP_LOGW(TAG, "a torn record of id %lu written into slot %d; restart now", (unsigned long) (store_last_id + 1),
             slot);
    xSemaphoreGive(store_lock);
    return err;
}
