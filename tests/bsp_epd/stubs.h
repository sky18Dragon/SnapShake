/* The few ESP-IDF names bsp_epd.c uses, backed by the panel model in
 * test_epd.c. run.sh generates forwarding headers for the real paths. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_NOT_SUPPORTED 0x106
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERR_INVALID_RESPONSE 0x108
#define esp_err_to_name(e) ((void)(e), "err")
#define ESP_LOGI(tag, ...) do { if (0) printf("%s", tag), printf(__VA_ARGS__); } while (0)
#define ESP_LOGE ESP_LOGI

typedef struct { uint64_t pin_bit_mask; int mode; } gpio_config_t;
enum { GPIO_MODE_INPUT, GPIO_MODE_OUTPUT };
static inline esp_err_t gpio_config(const gpio_config_t *c) { (void)c; return ESP_OK; }
esp_err_t gpio_set_level(int pin, uint32_t level);
int gpio_get_level(int pin);

enum { SPI2_HOST = 1, SPI_DMA_CH_AUTO = 3 };
#define SPI_DEVICE_HALFDUPLEX 1
#define SPI_DEVICE_3WIRE 2
#define SPI_TRANS_USE_RXDATA 4
#define SPI_TRANS_USE_TXDATA 8
typedef struct { int sclk_io_num, mosi_io_num, miso_io_num, quadwp_io_num, quadhd_io_num, data4_io_num, data5_io_num, data6_io_num, data7_io_num, max_transfer_sz; } spi_bus_config_t;
typedef struct { int mode, clock_speed_hz, spics_io_num, queue_size; uint32_t flags; } spi_device_interface_config_t;
typedef struct { uint32_t flags; size_t length, rxlength; const void *tx_buffer; uint8_t tx_data[4], rx_data[4]; } spi_transaction_t;
typedef const spi_device_interface_config_t *spi_device_handle_t;
static inline esp_err_t spi_bus_initialize(int h, const spi_bus_config_t *b, int d) { (void)h; (void)b; (void)d; return ESP_OK; }
esp_err_t spi_bus_add_device(int host, const spi_device_interface_config_t *cfg, spi_device_handle_t *out);
esp_err_t spi_bus_remove_device(spi_device_handle_t dev);
esp_err_t spi_device_polling_transmit(spi_device_handle_t dev, spi_transaction_t *t);

#define MALLOC_CAP_DMA 0
#define heap_caps_malloc(n, caps) malloc(n)
int64_t esp_timer_get_time(void);
#define pdMS_TO_TICKS(ms) (ms)
static inline void vTaskDelay(int ticks) { (void)ticks; }
