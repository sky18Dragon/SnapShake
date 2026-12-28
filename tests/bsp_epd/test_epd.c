/* Runs bsp_epd.c against a small SSD1677 model. One scenario per process,
 * because the driver keeps its state for the process lifetime. The model
 * checks command order and RAM contents; it says nothing about real timing. */
#include "bsp_epd.h"
#include "bsp_pins.h"
#include "stubs.h"

#include <stdio.h>
#include <string.h>

static int s_failures;
#define CHECK(cond) do { if (!(cond)) { s_failures++; printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static struct {
    int level[64];
    uint8_t id, cmd, sequence;
    int idle_busy;
    bool stuck, supply, waveform, deaf, resetting;
    uint8_t ram24[BSP_EPD_FRAME_BYTES], ram26[BSP_EPD_FRAME_BYTES], image[BSP_EPD_FRAME_BYTES];
    size_t pos;
    uint8_t log[32];
    int log_len, devices;
    int64_t now;
} P;

int64_t esp_timer_get_time(void) { return P.now += 1000000; }

int gpio_get_level(int pin)
{
    if (pin != BSP_PIN_EPD_BUSY) return P.level[pin];
    const bool resetting = P.resetting;
    P.resetting = false;  /* one busy pulse per soft reset */
    return P.stuck || P.idle_busy || resetting;
}

esp_err_t gpio_set_level(int pin, uint32_t level)
{
    if (pin == BSP_PIN_EPD_RST && !level) {
        CHECK(!P.supply);  /* never reset a panel whose supply is running */
        P.waveform = false;
    }
    P.level[pin] = (int)level;
    return ESP_OK;
}

esp_err_t spi_bus_add_device(int host, const spi_device_interface_config_t *cfg, spi_device_handle_t *out)
{
    (void)host;
    spi_device_interface_config_t *copy = malloc(sizeof(*copy));
    *copy = *cfg;
    *out = copy;
    P.devices++;
    return ESP_OK;
}

esp_err_t spi_bus_remove_device(spi_device_handle_t dev)
{
    free((void *)dev);
    P.devices--;
    return ESP_OK;
}

static void run_sequence(void)
{
    P.log[P.log_len++] = P.sequence;
    switch (P.sequence) {
    case 0xF7: memcpy(P.image, P.ram24, sizeof(P.image)); break;
    case 0x0C: CHECK(P.supply && P.waveform); /* fall through */
    case 0xFC:
        CHECK(!memcmp(P.ram26, P.image, sizeof(P.image)));  /* old image must match the panel */
        memcpy(P.image, P.ram24, sizeof(P.image));
        P.supply = P.waveform = true;
        break;
    case 0xFF:
        CHECK(!P.supply);
        for (size_t i = 0; i < sizeof(P.image); i++) {
            const uint8_t driven = P.ram24[i] ^ P.ram26[i];
            P.image[i] = (uint8_t)((P.image[i] & ~driven) | (P.ram24[i] & driven));
        }
        P.waveform = false;  /* supply and clock are off again */
        break;
    case 0x03: P.supply = false; break;
    case 0xD7: CHECK(!P.supply); break;
    default: CHECK(!"unexpected sequence");
    }
}

esp_err_t spi_device_polling_transmit(spi_device_handle_t dev, spi_transaction_t *t)
{
    CHECK(P.level[BSP_PIN_SD_CS] == 1);  /* microSD must be deselected on the shared bus */
    if (t->flags & SPI_TRANS_USE_RXDATA) {
        CHECK(dev->flags == (SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE));
        CHECK(P.cmd == 0x70 && P.level[BSP_PIN_EPD_DC] == 1);
        t->rx_data[0] = P.id;
        return ESP_OK;
    }
    const uint8_t *tx = t->flags & SPI_TRANS_USE_TXDATA ? t->tx_data : t->tx_buffer;
    const size_t n = t->length / 8;
    if (!P.level[BSP_PIN_EPD_DC]) {
        P.cmd = tx[0];
        P.pos = 0;
        CHECK(P.cmd != 0x32);  /* custom waveforms are forbidden */
        if (P.cmd == 0x12) P.resetting = !P.deaf;
        if (P.cmd == 0x20) run_sequence();
        return ESP_OK;
    }
    if (P.cmd == 0x22) P.sequence = tx[0];
    if (P.cmd == 0x24 || P.cmd == 0x26) {
        CHECK(P.pos + n <= BSP_EPD_FRAME_BYTES);
        memcpy((P.cmd == 0x24 ? P.ram24 : P.ram26) + P.pos, tx, n);
        P.pos += n;
    }
    return ESP_OK;
}

static uint8_t s_frame[BSP_EPD_FRAME_BYTES], s_prev[BSP_EPD_FRAME_BYTES], s_gray[BSP_EPD_GRAY4_FRAME_BYTES];

static bool panel_shows(const uint8_t *frame)
{
    for (int y = 0; y < BSP_EPD_HEIGHT; y++) {
        for (int x = 0; x < BSP_EPD_WIDTH; x++) {
            const bool want = frame[y * BSP_EPD_ROW_BYTES + x / 8] & (0x80 >> (x & 7));
            const bool have = P.image[x * (BSP_EPD_HEIGHT / 8) + y / 8] & (0x80 >> (y & 7));
            if (want != have) return false;
        }
    }
    return true;
}

static bool log_is(const char *expected)
{
    char text[128] = "";
    for (int i = 0, n = 0; i < P.log_len; i++) {
        n += snprintf(text + n, sizeof(text) - n, "%s%02X", i ? " " : "", P.log[i]);
    }
    if (!strcmp(text, expected)) return true;
    printf("sequence log: %s, expected: %s\n", text, expected);
    return false;
}

static esp_err_t next_step(int step)
{
    memcpy(s_prev, s_frame, sizeof(s_frame));
    for (int i = step; i < BSP_EPD_FRAME_BYTES; i += 7) s_frame[i] &= (uint8_t)(0x5A + step);
    return bsp_epd_sequence_step(s_frame, s_prev);
}

static void start_white(void)
{
    memset(s_frame, 0xFF, sizeof(s_frame));
    CHECK(bsp_epd_init() == ESP_OK);
    CHECK(bsp_epd_update(s_frame, NULL, true) == ESP_OK);
}

static void test_play(void)
{
    CHECK(bsp_epd_init() == ESP_OK && P.devices == 1);
    CHECK(bsp_epd_sequence_step(s_frame, s_prev) == ESP_ERR_INVALID_STATE);
    start_white();
    for (int k = 1; k <= 3; k++) CHECK(next_step(k) == ESP_OK && panel_shows(s_frame));
    CHECK(P.supply && bsp_epd_sequence_end() == ESP_OK && !P.supply);
    CHECK(bsp_epd_sequence_end() == ESP_OK);
    CHECK(bsp_epd_update_gray4(s_gray) == ESP_OK);
    CHECK(next_step(4) == ESP_ERR_INVALID_STATE);
    CHECK(bsp_epd_sequence_step(s_frame, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(log_is("F7 FC 0C 0C 03 D7"));
}

static void test_forgotten_end(void)
{
    start_white();
    CHECK(next_step(1) == ESP_OK);
    CHECK(bsp_epd_update_gray4(s_gray) == ESP_OK && !P.supply);
    CHECK(bsp_epd_update(s_frame, NULL, true) == ESP_OK && next_step(2) == ESP_OK);
    CHECK(bsp_epd_update(s_frame, NULL, true) == ESP_OK && !P.supply && panel_shows(s_frame));
    CHECK(log_is("F7 FC 03 D7 F7 FC 03 F7"));
}

/* The panel shows an unknown photo from before the reset; only the last rows
 * are redrawn. */
static void test_changed(void)
{
    static uint8_t shown[BSP_EPD_FRAME_BYTES];
    const size_t border = 720 * BSP_EPD_ROW_BYTES;
    for (size_t i = 0; i < sizeof(P.image); i++) P.image[i] = (uint8_t)(i * 37);
    CHECK(bsp_epd_update_changed(s_frame, s_prev) == ESP_ERR_INVALID_STATE);
    CHECK(bsp_epd_init() == ESP_OK);
    CHECK(bsp_epd_update_changed(s_frame, NULL) == ESP_ERR_INVALID_ARG);
    for (int y = 0; y < BSP_EPD_HEIGHT; y++) {
        for (int x = 0; x < BSP_EPD_WIDTH; x++) {
            if (P.image[x * (BSP_EPD_HEIGHT / 8) + y / 8] & (0x80 >> (y & 7)))
                shown[y * BSP_EPD_ROW_BYTES + x / 8] |= (uint8_t)(0x80 >> (x & 7));
        }
    }
    CHECK(panel_shows(shown));
    memset(s_frame, 0xFF, sizeof(s_frame));
    memset(s_prev, 0xFF, sizeof(s_prev));
    for (size_t i = border; i < sizeof(s_frame); i++) {
        s_frame[i] = shown[i] = (uint8_t)(i * 11);
        s_prev[i] = (uint8_t)~s_frame[i];
    }
    CHECK(bsp_epd_update_changed(s_frame, s_prev) == ESP_OK && panel_shows(shown));
    CHECK(next_step(1) == ESP_ERR_INVALID_STATE);  /* the photo is unknown to the controller */
    start_white();
    CHECK(next_step(1) == ESP_OK && P.supply);
    CHECK(bsp_epd_update_changed(s_frame, s_frame) == ESP_OK && !P.supply && panel_shows(s_frame));
    CHECK(log_is("FF F7 FC 03 FF"));
}

static void test_timeout(void)
{
    start_white();
    CHECK(next_step(1) == ESP_OK);
    P.stuck = true;
    CHECK(next_step(2) == ESP_ERR_TIMEOUT);
    CHECK(next_step(3) == ESP_ERR_INVALID_STATE);
    CHECK(bsp_epd_sequence_end() == ESP_ERR_TIMEOUT);
    P.stuck = false;
    CHECK(bsp_epd_update(s_frame, s_prev, false) == ESP_OK && panel_shows(s_frame));
    CHECK(log_is("F7 FC 0C 03 F7"));
}

static void test_deaf(void)
{
    CHECK(bsp_epd_init() == ESP_OK);
    P.deaf = true;
    CHECK(bsp_epd_update(s_frame, NULL, true) == ESP_ERR_INVALID_RESPONSE);
    CHECK(bsp_epd_update_gray4(s_gray) == ESP_ERR_INVALID_RESPONSE);
    CHECK(bsp_epd_update_changed(s_frame, s_prev) == ESP_ERR_INVALID_RESPONSE);
    CHECK(P.log_len == 0);
    P.deaf = false;
    start_white();
    CHECK(panel_shows(s_frame));
}

static void test_unsupported(void)
{
    CHECK(bsp_epd_init() == ESP_ERR_NOT_SUPPORTED && P.devices == 0);
    CHECK(bsp_epd_update(s_frame, NULL, true) == ESP_ERR_INVALID_STATE);
    CHECK(bsp_epd_update_gray4(s_gray) == ESP_ERR_INVALID_STATE);
    CHECK(bsp_epd_sequence_step(s_frame, s_prev) == ESP_ERR_INVALID_STATE);
    CHECK(P.log_len == 0);
}

int main(int argc, char **argv)
{
    const char *name = argc > 1 ? argv[1] : "";
    P.id = 0xFF;
    if (!strcmp(name, "play")) test_play();
    else if (!strcmp(name, "forgotten_end")) test_forgotten_end();
    else if (!strcmp(name, "changed")) test_changed();
    else if (!strcmp(name, "timeout")) test_timeout();
    else if (!strcmp(name, "deaf")) test_deaf();
    else if (!strcmp(name, "ssd2677_id")) { P.id = 0x07; test_unsupported(); }
    else if (!strcmp(name, "ssd2677_busy")) { P.idle_busy = 1; test_unsupported(); }
    else return 2;
    printf("bsp_epd %-14s %s\n", name, s_failures ? "FAILED" : "PASSED");
    return s_failures != 0;
}
