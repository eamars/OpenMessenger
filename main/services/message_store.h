#ifndef MESSAGE_STORE_H_
#define MESSAGE_STORE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/*
 * The kept messages (ADR-001): the last MESSAGE_SLOTS, in the `messages` partition, one 4 KB sector each, kept
 * through a restart. When full, a new message takes the oldest one's place. Held in PSRAM too, so reading costs no
 * flash access. Any task may call it.
 */

#define MESSAGE_SLOTS 64
#define MESSAGE_FROM_MAX 32         // bytes of UTF-8
#define MESSAGE_TEXT_MAX 2000       // bytes of UTF-8: one sector holds about 4,000; the reason is in ADR-001

typedef struct {
    uint32_t id;                    // counts up from 1 over the unit's life; the newest has the highest
    int64_t time;                   // seconds since 1970 when it arrived, 0 when the clock was not set
    bool read;
    uint8_t from_len;
    uint16_t text_len;
    char from[MESSAGE_FROM_MAX + 1];
    char text[MESSAGE_TEXT_MAX + 1];
} message_t;

// Told of each new message, after it is stored
typedef void (*message_listener_t)(uint32_t id);

/**
 * Read the partition: every slot whose record is whole (its CRC) is a message; the rest are empty.
 */
esp_err_t message_store_init(void);

/**
 * Check a message, store it, and tell the listener. Control characters are dropped first (a newline is kept in the
 * text), then the limits are checked: from 1 to MESSAGE_FROM_MAX bytes, text 1 to MESSAGE_TEXT_MAX bytes, both UTF-8.
 *
 * @param id the new message's id, when stored.
 * @param why a sentence saying what is wrong, when refused, for the agent that posted it.
 * @return true when stored.
 */
bool message_store_post(const char *from, size_t from_len, const char *text, size_t text_len, int64_t time,
                        uint32_t *id, char *why, size_t why_len);

size_t message_store_count(void);

size_t message_store_unread(void);

/**
 * A copy of a message.
 *
 * @param index 0 the newest.
 * @return false when there is no such message.
 */
bool message_store_copy(size_t index, message_t *out);

/**
 * A message's index (0 the newest), or -1 when it is no longer kept.
 */
int message_store_index(uint32_t id);

/**
 * Mark a message read: one word of its record cleared, no erase.
 */
void message_store_mark_read(uint32_t id);

void message_store_set_listener(message_listener_t listener);

/**
 * Erase every message (tests). Ids go on counting from the last.
 */
esp_err_t message_store_clear(void);

/**
 * For the test of a power cut: a message's record written only half into the slot it would take, as a cut in the
 * middle of a write leaves it. Nothing in RAM changes; restart the unit after it.
 */
esp_err_t message_store_write_torn(const char *from, const char *text);

#endif  // MESSAGE_STORE_H_
