#ifndef MINI12864_PORT_H_
#define MINI12864_PORT_H_

/*
 * What a port gives the driver's core: the chip's side, nothing of the panel's. A port is a C file that defines these
 * functions, plus its own init, which the app calls with the pins and the bus before mini12864_init(). This
 * repository's is port/esp_idf/.
 *
 * The core calls mini12864_port_send() only from mini12864_init() and from mini12864_refresh(), never at once from
 * two tasks.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Bytes for the panel: its commands (A0 low) or its display data (A0 high)
typedef struct {
    const uint8_t *bytes;
    uint16_t len;
    bool data;
} mini12864_chunk_t;

/**
 * The reset pulse: the reset line low, then high, then the controller's time to come up (6 ms is enough).
 */
void mini12864_port_reset(void);

/**
 * Send chunks in order, A0 set for each; return once the last byte is out. The calling task may sleep meanwhile (the
 * ESP-IDF port lets DMA send). The bytes are in memory mini12864_port_alloc(..., true) gave, or in the core's static
 * data, at most 4 bytes then.
 */
void mini12864_port_send(const mini12864_chunk_t *chunks, size_t count);

/**
 * Memory for the driver's buffers, kept for good.
 *
 * @param dma true for the frames the refresh sends: memory the port's sending can read.
 * @return NULL when there is none.
 */
void *mini12864_port_alloc(size_t size, bool dma);

/**
 * A lock around the core's few shared values, held for microseconds.
 */
void mini12864_port_lock(void);

void mini12864_port_unlock(void);

/**
 * Sleep until mini12864_port_wake(), or a refresh's period has passed; one task waits at a time.
 */
void mini12864_port_wait(void);

void mini12864_port_wake(void);

/**
 * A count of microseconds, for the driver's timings; it may wrap.
 */
uint32_t mini12864_port_us(void);

/**
 * Begin calling mini12864_refresh() MINI12864_REFRESH_HZ times a second, from a task that may sleep in
 * mini12864_port_send().
 *
 * @return false when it could not.
 */
bool mini12864_port_start(void);

#ifdef __cplusplus
}
#endif

#endif  // MINI12864_PORT_H_
