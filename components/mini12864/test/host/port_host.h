#ifndef PORT_HOST_H_
#define PORT_HOST_H_

#include <stdbool.h>
#include <stdint.h>

// The UC1701's memory: 8 pages of 132 columns
#define HOST_COLUMNS 132

typedef struct {
    uint8_t memory[8][HOST_COLUMNS];
    int page;
    int column;
    uint8_t contrast;
    bool columns_reversed;
    bool inverted;
    int sends;              // calls of mini12864_port_send()
    int pages_written;      // display data chunks
} host_panel_t;

extern host_panel_t host_panel;

#endif  // PORT_HOST_H_
