/*
    The mini 12864's panel, a UC1701 on SPI, ported from the OpenTrickler firmware's src/display.c (its ADR-010,
    gate 4), whose set-up is the one u8g2's driver sent, byte for byte. The panel keeps the frame it shows in its own
    memory, in pages of 8 rows, a byte a column with the top row the lowest bit, so only the pages that changed are sent.
*/
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"

#include "board_cfg.h"
#include "display.h"

#define TAG "Display"

// OpenTrickler's rate; the UC1701 takes up to about 20 MHz, and a whole frame at 4 MHz is about 2 ms
#define DISPLAY_SPI_HZ (4 * 1000 * 1000)
// The controller has 132 columns; turned 180 degrees, the panel's 128 start at the fifth
#define DISPLAY_FLIPPED_COLUMN 4

static spi_device_handle_t display_spi;
static uint8_t display_first_column = 0;
static uint8_t display_contrast_level = 0x3f;

static const uint8_t display_setup[] = {
    0xe2,           // reset
    0xae,           // display off
    0x40,           // start line 0
    0xa0,           // columns as wired
    0xc8,           // rows as wired
    0xa6,           // a 1 is a lit pixel, not inverted
    0xa2,           // bias 1/9
    0x2f,           // power: booster, regulator and follower on
    0xf8, 0x00,     // booster 4x
    0x23,           // V0 resistor ratio
    0x81, 0x27,     // contrast, set again below
    0xac,           // indicator
    0xae,           // display off
    0xa5,           // every pixel on, while off
};
static const uint8_t display_on[] = {
    0xa4,           // pixels from memory
    0xaf,           // display on
    0x81, 0x3f,     // contrast at its most, as OpenTrickler
};
static const uint8_t display_upright[] = {0xa0, 0xc8};
static const uint8_t display_flipped[] = {0xa1, 0xc0};


// Bytes out while the chip is selected, polled: a page is 131 bytes, shorter than an interrupt's round trip. Without
// DMA a transfer carries at most SOC_SPI_MAXIMUM_BUFFER_SIZE (64) bytes, so a page goes in pieces; CS is ours and
// stays low across them (a whole page in one transfer was refused and the unit restarted, 2026-11-23)
static void display_write(const uint8_t *bytes, size_t len) {
    for (size_t at = 0; at < len; at += SOC_SPI_MAXIMUM_BUFFER_SIZE) {
        size_t piece = len - at < SOC_SPI_MAXIMUM_BUFFER_SIZE ? len - at : SOC_SPI_MAXIMUM_BUFFER_SIZE;
        spi_transaction_t transaction = {
            .length = piece * 8,
            .tx_buffer = bytes + at,
        };
        ESP_ERROR_CHECK(spi_device_polling_transmit(display_spi, &transaction));
    }
}


// Commands, with A0 low. CS is ours, not the driver's: A0 changes between the address and the data of one page
static void display_commands(const uint8_t *commands, size_t len) {
    gpio_set_level(DISPLAY_CS_PIN, 0);
    gpio_set_level(DISPLAY_A0_PIN, 0);
    display_write(commands, len);
    gpio_set_level(DISPLAY_CS_PIN, 1);
}


// One page of 128 columns at the panel's first column. A polled transfer returns once the last bit is out, so A0
// changes between bytes, never during one
static void display_write_page(int page, const uint8_t *columns) {
    uint8_t address[] = {
        (uint8_t) (0x10 | (display_first_column >> 4)),
        (uint8_t) (display_first_column & 0x0f),
        (uint8_t) (0xb0 | page),
    };
    gpio_set_level(DISPLAY_CS_PIN, 0);
    gpio_set_level(DISPLAY_A0_PIN, 0);
    display_write(address, sizeof(address));
    gpio_set_level(DISPLAY_A0_PIN, 1);
    display_write(columns, DISPLAY_WIDTH);
    gpio_set_level(DISPLAY_CS_PIN, 1);
}


esp_err_t display_init(bool flipped) {
    spi_bus_config_t bus = {
        .sclk_io_num = DISPLAY_SCK_PIN,
        .mosi_io_num = DISPLAY_MOSI_PIN,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = SOC_SPI_MAXIMUM_BUFFER_SIZE,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(DISPLAY_SPI_HOST, &bus, SPI_DMA_DISABLED), TAG, "SPI bus");
    spi_device_interface_config_t device = {
        .clock_speed_hz = DISPLAY_SPI_HZ,
        .mode = 0,
        .spics_io_num = -1,
        .queue_size = 1,
    };
    ESP_RETURN_ON_ERROR(spi_bus_add_device(DISPLAY_SPI_HOST, &device, &display_spi), TAG, "SPI device");

    gpio_config_t outputs = {
        .pin_bit_mask = (1ULL << DISPLAY_CS_PIN) | (1ULL << DISPLAY_A0_PIN) | (1ULL << DISPLAY_RESET_PIN),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&outputs), TAG, "pins");
    gpio_set_level(DISPLAY_CS_PIN, 1);
    gpio_set_level(DISPLAY_A0_PIN, 0);

    // The reset pulse, then 6 ms for the controller to come up
    gpio_set_level(DISPLAY_RESET_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(1));
    gpio_set_level(DISPLAY_RESET_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(1));
    gpio_set_level(DISPLAY_RESET_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(6));

    display_commands(display_setup, sizeof(display_setup));
    display_commands(display_on, sizeof(display_on));
    display_set_flipped(flipped);

    uint8_t blank[DISPLAY_WIDTH];
    memset(blank, 0, sizeof(blank));
    for (int page = 0; page < DISPLAY_PAGES; page += 1) {
        display_write_page(page, blank);
    }
    return ESP_OK;
}


void display_set_flipped(bool flipped) {
    if (flipped) {
        display_commands(display_flipped, sizeof(display_flipped));
        display_first_column = DISPLAY_FLIPPED_COLUMN;
    }
    else {
        display_commands(display_upright, sizeof(display_upright));
        display_first_column = 0;
    }
}


void display_set_contrast(uint8_t level) {
    display_contrast_level = level & 0x3f;
    uint8_t command[] = {0x81, display_contrast_level};
    display_commands(command, sizeof(command));
}


uint8_t display_contrast(void) {
    return display_contrast_level;
}


void display_invert(bool inverted) {
    uint8_t command = inverted ? 0xa7 : 0xa6;
    display_commands(&command, 1);
}


void display_send_pages(const uint8_t *rows, uint8_t pages) {
    uint8_t columns[DISPLAY_WIDTH];
    for (int page = 0; page < DISPLAY_PAGES; page += 1) {
        if ((pages & (1u << page)) == 0) {
            continue;
        }
        // The page's 8 rows turned into columns. Most of a screen is blank, so a byte of 8 blank pixels is passed by
        memset(columns, 0, sizeof(columns));
        for (int bit = 0; bit < 8; bit += 1) {
            const uint8_t *row = rows + (page * 8 + bit) * DISPLAY_ROW_BYTES;
            uint8_t row_bit = (uint8_t) (1u << bit);
            for (int byte = 0; byte < DISPLAY_ROW_BYTES; byte += 1) {
                uint8_t pixels = row[byte];
                if (pixels == 0) {
                    continue;
                }
                uint8_t *column = columns + byte * 8;
                for (int x = 0; x < 8; x += 1) {
                    if (pixels & (0x80u >> x)) {
                        column[x] |= row_bit;
                    }
                }
            }
        }
        display_write_page(page, columns);
    }
}
