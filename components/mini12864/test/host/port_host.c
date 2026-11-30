/*
    A port for the PC: the panel emulated in memory, as the UC1701 takes its bytes, so the tests read what a refresh
    left on it. One thread: a present that waits runs the refresh itself.
*/
#include <string.h>
#include <time.h>

#include "mini12864.h"
#include "mini12864_port.h"
#include "port_host.h"

host_panel_t host_panel;


static void host_command(const uint8_t *bytes, size_t len) {
    for (size_t at = 0; at < len; at += 1) {
        uint8_t c = bytes[at];
        if (c == 0x81 || c == 0xf8) {
            if (c == 0x81 && at + 1 < len) {
                host_panel.contrast = bytes[at + 1];
            }
            at += 1;
        }
        else if ((c & 0xf0) == 0xb0) {
            host_panel.page = c & 0x0f;
        }
        else if ((c & 0xf0) == 0x10) {
            host_panel.column = (host_panel.column & 0x0f) | ((c & 0x0f) << 4);
        }
        else if ((c & 0xf0) == 0x00) {
            host_panel.column = (host_panel.column & 0xf0) | (c & 0x0f);
        }
        else if (c == 0xa0 || c == 0xa1) {
            host_panel.columns_reversed = c == 0xa1;
        }
        else if (c == 0xa6 || c == 0xa7) {
            host_panel.inverted = c == 0xa7;
        }
    }
}


void mini12864_port_reset(void) {
    memset(&host_panel, 0, sizeof(host_panel));
}


void mini12864_port_send(const mini12864_chunk_t *chunks, size_t count) {
    host_panel.sends += 1;
    for (size_t idx = 0; idx < count; idx += 1) {
        const mini12864_chunk_t *chunk = &chunks[idx];
        if (!chunk->data) {
            host_command(chunk->bytes, chunk->len);
            continue;
        }
        host_panel.pages_written += 1;
        for (size_t at = 0; at < chunk->len; at += 1) {
            if (host_panel.page < 8 && host_panel.column < HOST_COLUMNS) {
                host_panel.memory[host_panel.page][host_panel.column] = chunk->bytes[at];
            }
            host_panel.column += 1;
        }
    }
}


void *mini12864_port_alloc(size_t size, bool dma) {
    static uint8_t pool[64 * 1024];
    static size_t used;
    (void) dma;
    if (used + size > sizeof(pool)) {
        return NULL;
    }
    void *out = pool + used;
    used += (size + 7) & ~(size_t) 7;
    return out;
}


void mini12864_port_lock(void) {
}


void mini12864_port_unlock(void) {
}


void mini12864_port_wait(void) {
    mini12864_refresh();
}


void mini12864_port_wake(void) {
}


uint32_t mini12864_port_us(void) {
    return (uint32_t) ((uint64_t) clock() * 1000000u / CLOCKS_PER_SEC);
}


bool mini12864_port_start(void) {
    return true;
}
