/*
    The driver's port for ESP-IDF (mini12864_port.h). The panel's bytes go by DMA, queued, so the refresh's task
    sleeps while a frame goes out; A0 changes between transactions only, set by the pre-transaction callback from
    each transaction's user field.
*/
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_struct.h"

#include "mini12864.h"
#include "mini12864_esp_idf.h"
#include "mini12864_port.h"

#define TAG "mini12864"

#define PORT_CLOCK_HZ (4 * 1000 * 1000)
// Transactions in flight: a refresh's 8 pages are 16, and the commands one more
#define PORT_QUEUE 17
#define PORT_TASK_STACK 3072

static mini12864_esp_idf_config_t port_config;
static spi_device_handle_t port_spi;
static spi_transaction_t port_transactions[PORT_QUEUE];
static SemaphoreHandle_t port_mutex;
static SemaphoreHandle_t port_signal;
static TaskHandle_t port_task;
static esp_timer_handle_t port_timer;


// In the SPI driver's interrupt: A0 for the transaction about to start. The register, not gpio_set_level(), so it
// runs while the flash's cache is off (the message store writes flash)
static void IRAM_ATTR port_pre_transfer(spi_transaction_t *transaction) {
    gpio_ll_set_level(&GPIO, port_config.a0, (uint32_t) (uintptr_t) transaction->user);
}


esp_err_t mini12864_esp_idf_init(const mini12864_esp_idf_config_t *config) {
    port_config = *config;
    spi_bus_config_t bus = {
        .sclk_io_num = config->sck,
        .mosi_io_num = config->mosi,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = MINI12864_WIDTH,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(config->host, &bus, SPI_DMA_CH_AUTO), TAG, "SPI bus");
    spi_device_interface_config_t device = {
        .clock_speed_hz = config->clock_hz > 0 ? config->clock_hz : PORT_CLOCK_HZ,
        .mode = 0,
        .spics_io_num = config->cs,
        .queue_size = PORT_QUEUE,
        .pre_cb = port_pre_transfer,
    };
    ESP_RETURN_ON_ERROR(spi_bus_add_device(config->host, &device, &port_spi), TAG, "SPI device");
    gpio_config_t outputs = {
        .pin_bit_mask = (1ULL << config->a0) | (1ULL << config->reset),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&outputs), TAG, "pins");
    gpio_set_level(config->a0, 0);
    gpio_set_level(config->reset, 1);
    port_mutex = xSemaphoreCreateMutex();
    port_signal = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(port_mutex != NULL && port_signal != NULL, ESP_ERR_NO_MEM, TAG, "locks");
    return ESP_OK;
}


void mini12864_port_reset(void) {
    gpio_set_level(port_config.reset, 1);
    vTaskDelay(pdMS_TO_TICKS(1));
    gpio_set_level(port_config.reset, 0);
    vTaskDelay(pdMS_TO_TICKS(1));
    gpio_set_level(port_config.reset, 1);
    vTaskDelay(pdMS_TO_TICKS(6));
}


void mini12864_port_send(const mini12864_chunk_t *chunks, size_t count) {
    size_t queued = 0;
    size_t done = 0;
    while (done < count) {
        while (queued < count && queued - done < PORT_QUEUE) {
            const mini12864_chunk_t *chunk = &chunks[queued];
            spi_transaction_t *transaction = &port_transactions[queued % PORT_QUEUE];
            *transaction = (spi_transaction_t) {
                .length = (size_t) chunk->len * 8,
                .user = (void *) (uintptr_t) (chunk->data ? 1 : 0),
            };
            if (chunk->len <= 4) {
                transaction->flags = SPI_TRANS_USE_TXDATA;
                for (int idx = 0; idx < chunk->len; idx += 1) {
                    transaction->tx_data[idx] = chunk->bytes[idx];
                }
            }
            else {
                transaction->tx_buffer = chunk->bytes;
            }
            ESP_ERROR_CHECK(spi_device_queue_trans(port_spi, transaction, portMAX_DELAY));
            queued += 1;
        }
        spi_transaction_t *finished;
        ESP_ERROR_CHECK(spi_device_get_trans_result(port_spi, &finished, portMAX_DELAY));
        done += 1;
    }
}


void *mini12864_port_alloc(size_t size, bool dma) {
    uint32_t caps = dma ? (MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL) : (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return heap_caps_malloc(size, caps);
}


void mini12864_port_lock(void) {
    xSemaphoreTake(port_mutex, portMAX_DELAY);
}


void mini12864_port_unlock(void) {
    xSemaphoreGive(port_mutex);
}


void mini12864_port_wait(void) {
    xSemaphoreTake(port_signal, pdMS_TO_TICKS(1000 / MINI12864_REFRESH_HZ + 1));
}


void mini12864_port_wake(void) {
    xSemaphoreGive(port_signal);
}


uint32_t mini12864_port_us(void) {
    return (uint32_t) esp_timer_get_time();
}


static void port_refresh_task(void *arg) {
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        mini12864_refresh();
    }
}


static void port_tick(void *arg) {
    xTaskNotifyGive(port_task);
}


bool mini12864_port_start(void) {
    BaseType_t made = xTaskCreatePinnedToCore(port_refresh_task, "mini12864", PORT_TASK_STACK, NULL,
                                              port_config.task_priority, &port_task, port_config.task_core);
    if (made != pdPASS) {
        ESP_LOGE(TAG, "Failed to create the refresh's task");
        return false;
    }
    esp_timer_create_args_t timer = {
        .callback = port_tick,
        .name = "mini12864",
    };
    if (esp_timer_create(&timer, &port_timer) != ESP_OK ||
        esp_timer_start_periodic(port_timer, 1000000 / MINI12864_REFRESH_HZ) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start the refresh's timer");
        return false;
    }
    return true;
}
