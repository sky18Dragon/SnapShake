/*
 * MIT License
 *
 * Copyright (c) 2026 JoJang2u
 * Copyright (c) 2026 limengdu
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 *
 * SSD1677 panel protocol and refresh sequence reference:
 * Seeed-reTerminal-E10xx-Firmware factory_fw,
 * components/seeed_epaper/driver/ssd1677.c.
 *
 * Ported from the imported hardware reference esp32/main/epd_ssd1677.c: the panel
 * protocol, refresh sequences and the portrait transpose are unchanged;
 * the reference epd_panel_t abstraction is dropped in favour of the plain
 * bsp_epd_* API, and a NULL `prev` forces a full refresh.
 *
 * SnapShake additions: controller identification (Seeed OSHW-reTerminal-Sticky
 * epaper_panel.c, 53b67d8) and refresh sequences that keep the panel supply on
 * (sticky-dino-game bsp_epd.c, f901305). Panel OTP waveforms only.
 */
#include "bsp_epd.h"
#include "bsp_pins.h"

#include <string.h>
#include <stdlib.h>
#include <stdatomic.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bsp_epd";

#define EPD_HOST        SPI2_HOST
#define EPD_W           800  /* native panel width  (logical height) */
#define EPD_H           480  /* native panel height (logical width) */
#define EPD_ROW_BYTES   (EPD_W / 8)
#define EPD_CHUNK_ROWS  40
#define EPD_CHUNK_BYTES (EPD_ROW_BYTES * EPD_CHUNK_ROWS)
#define EPD_BUSY_TIMEOUT_MS 30000
#define EPD_RESET_ATTEMPTS  3

/* Command 0x22 update sequences. */
#define EPD_SEQ_FULL         0xF7
#define EPD_SEQ_FAST         0xFF  /* power up, fast refresh, power down */
#define EPD_SEQ_FAST_HOLD    0xFC  /* same, supply stays on */
#define EPD_SEQ_FAST_REPEAT  0x0C  /* supply on and waveform already loaded */
#define EPD_SEQ_POWER_OFF    0x03

#define EPD_CMD_CHIP_ID      0x70
#define EPD_CHIP_ID_SSD2677  0x07
#define EPD_ID_SPI_HZ        (2 * 1000 * 1000)

static spi_device_handle_t s_spi;
static uint8_t *s_chunk;
static bool s_ready;
static atomic_flag s_busy = ATOMIC_FLAG_INIT;
static bool s_full_needed = true;
static bool s_partial_prepared;
static bool s_supply_on;

static esp_err_t epd_write(bool data, const uint8_t *buf, size_t len)
{
    esp_err_t ret = gpio_set_level(BSP_PIN_EPD_DC, data);
    if (ret != ESP_OK) return ret;
    while (len) {
        size_t n = len < EPD_CHUNK_BYTES ? len : EPD_CHUNK_BYTES;
        memcpy(s_chunk, buf, n);
        spi_transaction_t t = {.length = n * 8, .tx_buffer = s_chunk};
        esp_err_t err = spi_device_polling_transmit(s_spi, &t);
        if (err != ESP_OK) return err;
        buf += n;
        len -= n;
    }
    return ESP_OK;
}

static esp_err_t epd_cmd(uint8_t cmd, const uint8_t *data, size_t len)
{
    esp_err_t err = epd_write(false, &cmd, 1);
    if (err == ESP_OK && len) err = epd_write(true, data, len);
    return err;
}

static esp_err_t epd_wait_idle(void)
{
    int64_t give_up = esp_timer_get_time() + EPD_BUSY_TIMEOUT_MS * 1000LL;
    while (gpio_get_level(BSP_PIN_EPD_BUSY) == 1) {
        if (esp_timer_get_time() > give_up) return ESP_ERR_TIMEOUT;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return ESP_OK;
}

/* A controller that misses commands still lets refreshes "finish" without
 * driving the panel. BUSY going high right after the reset command proves it
 * is listening; retry in case this task was held up past the busy pulse. */
static esp_err_t epd_soft_reset(void)
{
    for (int i = 0; i < EPD_RESET_ATTEMPTS; i++) {
        esp_err_t err = epd_cmd(0x12, NULL, 0);
        if (err != ESP_OK) return err;
        const bool answered = gpio_get_level(BSP_PIN_EPD_BUSY) == 1;
        err = epd_wait_idle();
        if (err != ESP_OK || answered) return err;
    }
    ESP_LOGE(TAG, "panel ignores commands");
    return ESP_ERR_INVALID_RESPONSE;
}

static esp_err_t epd_run_sequence(uint8_t sequence)
{
    esp_err_t err = epd_cmd(0x22, &sequence, 1);
    if (err == ESP_OK) err = epd_cmd(0x20, NULL, 0);
    if (err == ESP_OK) err = epd_wait_idle();
    return err;
}

static esp_err_t epd_supply_off(void)
{
    if (!s_supply_on) return ESP_OK;
    s_supply_on = false;
    s_partial_prepared = false;
    return epd_run_sequence(EPD_SEQ_POWER_OFF);
}

static void ssd1677_transpose_rows(uint8_t *dst, const uint8_t *src,
                                   int first_row, int rows, int logical_width, int logical_height)
{
    int src_stride = logical_width / 8;
    int dst_stride = logical_height / 8;
    for (int row = 0; row < rows; row++) {
        int src_x = first_row + row;
        uint8_t mask = (uint8_t)(0x80 >> (src_x & 7));
        uint8_t *out = dst + (size_t)row * dst_stride;
        for (int col = 0; col < dst_stride; col++) {
            uint8_t byte = 0;
            for (int bit = 0; bit < 8; bit++) {
                int src_y = col * 8 + bit;
                byte = (uint8_t)(byte << 1 | !!(src[(size_t)src_y * src_stride + src_x / 8] & mask));
            }
            out[col] = byte;
        }
    }
}

static void ssd1677_gray4_plane_rows(uint8_t *dst, const uint8_t *src,
                                     int first_row, int rows, int logical_width,
                                     int logical_height, int plane)
{
    int src_stride = logical_width / 4;
    int dst_stride = logical_height / 8;
    for (int row = 0; row < rows; row++) {
        int src_x = first_row + row;
        uint8_t *out = dst + (size_t)row * dst_stride;
        for (int col = 0; col < dst_stride; col++) {
            uint8_t byte = 0;
            for (int bit = 0; bit < 8; bit++) {
                int src_y = col * 8 + bit;
                uint8_t gray = (uint8_t)(src[(size_t)src_y * src_stride + src_x / 4]
                                         >> (6 - 2 * (src_x & 3)) & 3);
                byte = (uint8_t)(byte << 1 | !((gray >> plane) & 1));
            }
            out[col] = byte;
        }
    }
}

static esp_err_t epd_frame(uint8_t cmd, const uint8_t *frame)
{
    esp_err_t err = epd_write(false, &cmd, 1);
    if (err != ESP_OK) return err;
    err = gpio_set_level(BSP_PIN_EPD_DC, 1);
    if (err != ESP_OK) return err;
    for (int y = 0; y < EPD_H; y += EPD_CHUNK_ROWS) {
        ssd1677_transpose_rows(s_chunk, frame, y, EPD_CHUNK_ROWS,
                               BSP_EPD_WIDTH, BSP_EPD_HEIGHT);
        spi_transaction_t t = {.length = EPD_CHUNK_BYTES * 8, .tx_buffer = s_chunk};
        err = spi_device_polling_transmit(s_spi, &t);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

static esp_err_t epd_gray4_frame(uint8_t cmd, const uint8_t *frame, int plane)
{
    esp_err_t err = epd_write(false, &cmd, 1);
    if (err != ESP_OK) return err;
    err = gpio_set_level(BSP_PIN_EPD_DC, 1);
    if (err != ESP_OK) return err;
    for (int y = 0; y < EPD_H; y += EPD_CHUNK_ROWS) {
        ssd1677_gray4_plane_rows(s_chunk, frame, y, EPD_CHUNK_ROWS,
                                 BSP_EPD_WIDTH, BSP_EPD_HEIGHT, plane);
        spi_transaction_t t = {.length = EPD_CHUNK_BYTES * 8, .tx_buffer = s_chunk};
        err = spi_device_polling_transmit(s_spi, &t);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

/* The panel answers on its data-in line, so the read needs a temporary
 * three-wire device. BUSY idles high on the SSD2677 and low on the SSD1677,
 * which catches an SSD2677 whose reply was missed. */
static esp_err_t epd_identify(void)
{
    const spi_device_interface_config_t dev = {
        .mode = 0,
        .clock_speed_hz = EPD_ID_SPI_HZ,
        .spics_io_num = BSP_PIN_EPD_CS,
        .queue_size = 1,
        .flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE,
    };
    spi_device_handle_t reader;
    esp_err_t err = spi_bus_add_device(EPD_HOST, &dev, &reader);
    if (err != ESP_OK) return err;
    spi_transaction_t cmd = {
        .flags = SPI_TRANS_USE_TXDATA, .length = 8, .tx_data = {EPD_CMD_CHIP_ID},
    };
    spi_transaction_t reply = {.flags = SPI_TRANS_USE_RXDATA, .rxlength = 8};
    err = gpio_set_level(BSP_PIN_EPD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(50));  /* also lets the panel rail settle */
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_EPD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_EPD_DC, 0);
    if (err == ESP_OK) err = spi_device_polling_transmit(reader, &cmd);
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_EPD_DC, 1);
    if (err == ESP_OK) err = spi_device_polling_transmit(reader, &reply);
    esp_err_t removed = spi_bus_remove_device(reader);
    if (err == ESP_OK) err = removed;
    if (err != ESP_OK) return err;
    vTaskDelay(pdMS_TO_TICKS(30));
    const uint8_t id = reply.rx_data[0];
    const int busy = gpio_get_level(BSP_PIN_EPD_BUSY);
    const bool ssd2677 = id == EPD_CHIP_ID_SSD2677 || busy == 1;
    ESP_LOGI(TAG, "panel id 0x%02X, busy %d: %s", id, busy, ssd2677 ? "SSD2677" : "SSD1677");
    return ssd2677 ? ESP_ERR_NOT_SUPPORTED : ESP_OK;
}

/* One bus for the life of this boot. Card I/O must not turn the display on.
 * The caller serializes all transfers and waits for the display worker. */
esp_err_t bsp_epd_bus_init(void)
{
    static bool initialized;
    if (initialized) return ESP_OK;
    const gpio_config_t idle = {
        .pin_bit_mask = 1ULL << BSP_PIN_EPD_CS | 1ULL << BSP_PIN_SD_CS | 1ULL << BSP_PIN_SD_PWR,
        .mode = GPIO_MODE_OUTPUT,
    };
    esp_err_t err = gpio_set_level(BSP_PIN_SD_PWR, 0);
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_SD_CS, 1);
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_EPD_CS, 1);
    if (err == ESP_OK) err = gpio_config(&idle);
    if (err != ESP_OK) return err;
    const spi_bus_config_t bus = {
        .sclk_io_num = BSP_PIN_EPD_SCLK,
        .mosi_io_num = BSP_PIN_EPD_MOSI,
        .miso_io_num = BSP_PIN_EPD_MISO,  /* shared with the microSD card */
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .data4_io_num = -1, .data5_io_num = -1, .data6_io_num = -1, .data7_io_num = -1,
        .max_transfer_sz = 4096,
    };
    err = spi_bus_initialize(EPD_HOST, &bus, SPI_DMA_CH_AUTO);
    initialized = err == ESP_OK;
    return err;
}

static esp_err_t epd_init(void)
{
    if (s_ready) return ESP_OK;
    const gpio_config_t out = {
        .pin_bit_mask = 1ULL << BSP_PIN_EPD_DC | 1ULL << BSP_PIN_EPD_RST | 1ULL << BSP_PIN_EPD_EN |
                        1ULL << BSP_PIN_SD_CS,
        .mode = GPIO_MODE_OUTPUT,
    };
    const gpio_config_t busy = {
        .pin_bit_mask = 1ULL << BSP_PIN_EPD_BUSY,
        .mode = GPIO_MODE_INPUT,
    };
    esp_err_t err = bsp_epd_bus_init();
    if (err == ESP_OK) err = gpio_config(&out);
    /* Deselect the microSD slot on the shared bus. Measured on a device: with
     * this pin floating the panel misses commands and never refreshes. */
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_SD_CS, 1);
    if (err == ESP_OK) err = gpio_config(&busy);
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_EPD_EN, 1);
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_EPD_RST, 1);
    if (err != ESP_OK) return err;
    const spi_device_interface_config_t dev = {
        .mode = 0,
        .clock_speed_hz = BSP_EPD_SPI_HZ,
        .spics_io_num = BSP_PIN_EPD_CS,
        .queue_size = 1,
    };
    s_chunk = heap_caps_malloc(EPD_CHUNK_BYTES, MALLOC_CAP_DMA);
    if (!s_chunk) return ESP_ERR_NO_MEM;
    if (err == ESP_OK) err = epd_identify();
    if (err == ESP_OK) err = spi_bus_add_device(EPD_HOST, &dev, &s_spi);
    if (err != ESP_OK) {
        free(s_chunk);
        s_chunk = NULL;
    } else {
        s_ready = true;
    }
    return err;
}

static esp_err_t ssd1677_set_window(void)
{
    const uint8_t x_range[] = {0, 0, (EPD_W - 1) & 0xFF, (EPD_W - 1) >> 8};
    const uint8_t y_range[] = {0, 0, (EPD_H - 1) & 0xFF, (EPD_H - 1) >> 8};
    const uint8_t cursor[] = {0, 0};
    esp_err_t err = epd_cmd(0x44, x_range, sizeof(x_range));
    if (err == ESP_OK) err = epd_cmd(0x45, y_range, sizeof(y_range));
    if (err == ESP_OK) err = epd_cmd(0x4E, cursor, sizeof(cursor));
    if (err == ESP_OK) err = epd_cmd(0x4F, cursor, sizeof(cursor));
    return err;
}

/* Reset the controller and load the settings for a full or fast refresh. */
static esp_err_t ssd1677_setup(bool full)
{
    esp_err_t err = gpio_set_level(BSP_PIN_EPD_RST, 0);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(10));
        err = gpio_set_level(BSP_PIN_EPD_RST, 1);
    }
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(10));
        err = epd_wait_idle();
    }
    if (err == ESP_OK && full) err = epd_soft_reset();
    const uint8_t temp = 0x80, border = full ? 0x01 : 0x80;
    const uint8_t softstart[] = {0xAE, 0xC7, 0xC3, 0xC0, 0x80};
    const uint8_t driver[] = {(EPD_H - 1) & 0xFF, (EPD_H - 1) >> 8, 0x02};
    const uint8_t entry = 0x03;
    if (err == ESP_OK) err = epd_cmd(0x18, &temp, 1);
    if (err == ESP_OK) err = epd_cmd(0x3C, &border, 1);
    if (err == ESP_OK) err = epd_cmd(0x0C, softstart, sizeof(softstart));
    if (err == ESP_OK) err = epd_cmd(0x01, driver, sizeof(driver));
    if (err == ESP_OK) err = epd_cmd(0x11, &entry, 1);
    if (err == ESP_OK) err = epd_wait_idle();
    return err;
}

static esp_err_t epd_update(const uint8_t *frame, const uint8_t *prev, bool full)
{
    if (!s_ready) return ESP_ERR_INVALID_STATE;
    if (!frame) return ESP_ERR_INVALID_ARG;
    if (!prev) { full = true; prev = frame; }
    full = full || s_full_needed;
    esp_err_t err = epd_supply_off();
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_EPD_EN, 1);
    if (err == ESP_OK && (full || !s_partial_prepared)) err = ssd1677_setup(full);
    if (err == ESP_OK) err = ssd1677_set_window();
    if (err == ESP_OK) err = epd_frame(0x26, full ? frame : prev);
    if (err == ESP_OK) err = epd_frame(0x24, frame);
    const uint8_t update_control[] = {0, 0};
    if (err == ESP_OK && !full) err = epd_cmd(0x21, update_control, sizeof(update_control));
    int64_t start = esp_timer_get_time();
    if (err == ESP_OK) err = epd_run_sequence(full ? EPD_SEQ_FULL : EPD_SEQ_FAST);
    if (err == ESP_OK && !full) err = ssd1677_set_window();
    if (err == ESP_OK && !full) err = epd_frame(0x26, frame);
    if (err == ESP_OK && !full) err = epd_frame(0x24, frame);
    s_full_needed = err != ESP_OK;
    s_partial_prepared = err == ESP_OK && !full;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "e-paper refresh failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "e-paper %s refresh in %d ms", full ? "full" : "fast",
             (int)((esp_timer_get_time() - start) / 1000));
    return ESP_OK;
}

static esp_err_t epd_update_changed(const uint8_t *frame, const uint8_t *prev)
{
    if (!s_ready) return ESP_ERR_INVALID_STATE;
    if (!frame || !prev) return ESP_ERR_INVALID_ARG;
    esp_err_t err = epd_supply_off();
    s_full_needed = true;
    s_partial_prepared = false;
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_EPD_EN, 1);
    if (err == ESP_OK) err = epd_soft_reset();  /* may be the first use since power-up */
    if (err == ESP_OK) err = ssd1677_setup(false);
    const uint8_t update_control[] = {0, 0};
    if (err == ESP_OK) err = epd_cmd(0x21, update_control, sizeof(update_control));
    if (err == ESP_OK) err = ssd1677_set_window();
    if (err == ESP_OK) err = epd_frame(0x26, prev);
    if (err == ESP_OK) err = ssd1677_set_window();
    if (err == ESP_OK) err = epd_frame(0x24, frame);
    const int64_t start = esp_timer_get_time();
    if (err == ESP_OK) err = epd_run_sequence(EPD_SEQ_FAST);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "e-paper partial refresh failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "e-paper partial refresh in %d ms", (int)((esp_timer_get_time() - start) / 1000));
    return ESP_OK;
}

static esp_err_t epd_sequence_step(const uint8_t *frame, const uint8_t *prev)
{
    if (!frame || !prev) return ESP_ERR_INVALID_ARG;
    if (!s_ready || s_full_needed) return ESP_ERR_INVALID_STATE;
    esp_err_t err = ESP_OK;
    if (!s_partial_prepared) {
        const uint8_t update_control[] = {0, 0};
        err = ssd1677_setup(false);
        if (err == ESP_OK) err = epd_cmd(0x21, update_control, sizeof(update_control));
        if (err == ESP_OK) err = ssd1677_set_window();
        if (err == ESP_OK) err = epd_frame(0x26, prev);
    }
    if (err == ESP_OK) err = ssd1677_set_window();
    if (err == ESP_OK) err = epd_frame(0x24, frame);
    if (err == ESP_OK) {
        const uint8_t sequence = s_supply_on ? EPD_SEQ_FAST_REPEAT : EPD_SEQ_FAST_HOLD;
        s_supply_on = true;  /* assume on even if the refresh then fails */
        err = epd_run_sequence(sequence);
    }
    /* The next step compares against what is on the panel now. */
    if (err == ESP_OK) err = ssd1677_set_window();
    if (err == ESP_OK) err = epd_frame(0x26, frame);
    s_full_needed = err != ESP_OK;
    s_partial_prepared = err == ESP_OK;
    if (err != ESP_OK) ESP_LOGE(TAG, "e-paper sequence step failed: %s", esp_err_to_name(err));
    return err;
}

static esp_err_t epd_update_gray4(const uint8_t *frame)
{
    if (!s_ready) return ESP_ERR_INVALID_STATE;
    if (!frame) return ESP_ERR_INVALID_ARG;
    esp_err_t err = epd_supply_off();
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_EPD_EN, 1);
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_EPD_RST, 0);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(10));
        err = gpio_set_level(BSP_PIN_EPD_RST, 1);
    }
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(10));
        err = epd_wait_idle();
    }
    if (err == ESP_OK) err = epd_soft_reset();
    const uint8_t temp = 0x80, border = 0x00;
    const uint8_t softstart[] = {0xAE, 0xC7, 0xC3, 0xC0, 0x80};
    const uint8_t driver[] = {(EPD_H - 1) & 0xFF, (EPD_H - 1) >> 8, 0x02};
    const uint8_t entry = 0x03;
    if (err == ESP_OK) err = epd_cmd(0x18, &temp, 1);
    if (err == ESP_OK) err = epd_cmd(0x3C, &border, 1);
    if (err == ESP_OK) err = epd_cmd(0x0C, softstart, sizeof(softstart));
    if (err == ESP_OK) err = epd_cmd(0x01, driver, sizeof(driver));
    if (err == ESP_OK) err = epd_cmd(0x11, &entry, 1);
    if (err == ESP_OK) err = epd_wait_idle();
    if (err == ESP_OK) err = ssd1677_set_window();
    if (err == ESP_OK) err = epd_gray4_frame(0x24, frame, 1);
    if (err == ESP_OK) err = epd_gray4_frame(0x26, frame, 0);
    const uint8_t forced_temp[] = {0x67, 0x00};
    if (err == ESP_OK) err = epd_cmd(0x1A, forced_temp, sizeof(forced_temp));
    const uint8_t refresh = 0xD7;
    if (err == ESP_OK) err = epd_cmd(0x22, &refresh, 1);
    int64_t start = esp_timer_get_time();
    if (err == ESP_OK) err = epd_cmd(0x20, NULL, 0);
    if (err == ESP_OK) err = epd_wait_idle();
    s_full_needed = true;
    s_partial_prepared = false;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "e-paper gray4 refresh failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "e-paper gray4 refresh in %d ms",
             (int)((esp_timer_get_time() - start) / 1000));
    return ESP_OK;
}

esp_err_t bsp_epd_init(void)
{
    if (atomic_flag_test_and_set(&s_busy)) return ESP_ERR_INVALID_STATE;
    esp_err_t ret = epd_init();
    atomic_flag_clear(&s_busy);
    return ret;
}

esp_err_t bsp_epd_update(const uint8_t *frame, const uint8_t *prev, bool full)
{
    if (atomic_flag_test_and_set(&s_busy)) return ESP_ERR_INVALID_STATE;
    esp_err_t ret = epd_update(frame, prev, full);
    atomic_flag_clear(&s_busy);
    return ret;
}

esp_err_t bsp_epd_update_changed(const uint8_t *frame, const uint8_t *prev)
{
    if (atomic_flag_test_and_set(&s_busy)) return ESP_ERR_INVALID_STATE;
    esp_err_t ret = epd_update_changed(frame, prev);
    atomic_flag_clear(&s_busy);
    return ret;
}

esp_err_t bsp_epd_sequence_step(const uint8_t *frame, const uint8_t *prev)
{
    if (atomic_flag_test_and_set(&s_busy)) return ESP_ERR_INVALID_STATE;
    esp_err_t ret = epd_sequence_step(frame, prev);
    atomic_flag_clear(&s_busy);
    return ret;
}

esp_err_t bsp_epd_sequence_end(void)
{
    if (atomic_flag_test_and_set(&s_busy)) return ESP_ERR_INVALID_STATE;
    esp_err_t ret = epd_supply_off();
    atomic_flag_clear(&s_busy);
    return ret;
}

esp_err_t bsp_epd_update_gray4(const uint8_t *frame)
{
    if (atomic_flag_test_and_set(&s_busy)) return ESP_ERR_INVALID_STATE;
    esp_err_t ret = epd_update_gray4(frame);
    atomic_flag_clear(&s_busy);
    return ret;
}
