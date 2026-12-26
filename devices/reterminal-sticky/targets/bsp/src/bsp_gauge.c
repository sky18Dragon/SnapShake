/* Commands and units: TI BQ27220 Technical Reference Manual, SLUUBD4A,
 * sections 2.6, 2.8, 2.9 and 2.28. */
#include "bsp_gauge.h"
#include "bsp_i2c1.h"
#include "bsp_pins.h"

#include <stdint.h>

#include "esp_check.h"

static const char *TAG = "bsp_gauge";

#define GAUGE_TIMEOUT_MS   50
#define GAUGE_VOLTAGE      0x08
#define GAUGE_CURRENT      0x0C
#define GAUGE_REMAINING    0x10
#define GAUGE_DESIGN       0x3C

static i2c_master_dev_handle_t s_gauge;

static esp_err_t gauge_word(uint8_t command, uint16_t *word)
{
    uint8_t raw[2];
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(s_gauge, &command, 1, raw, sizeof(raw), GAUGE_TIMEOUT_MS),
                        TAG, "command 0x%02X", command);
    *word = (uint16_t)(raw[0] | raw[1] << 8);
    return ESP_OK;
}

esp_err_t bsp_gauge_read(bsp_gauge_t *out)
{
    if (!s_gauge) ESP_RETURN_ON_ERROR(bsp_i2c1_add(BSP_I2C_ADDR_GAUGE, &s_gauge), TAG, "add");
    uint16_t voltage, current, remaining, design;
    ESP_RETURN_ON_ERROR(gauge_word(GAUGE_VOLTAGE, &voltage), TAG, "voltage");
    ESP_RETURN_ON_ERROR(gauge_word(GAUGE_CURRENT, &current), TAG, "current");
    ESP_RETURN_ON_ERROR(gauge_word(GAUGE_REMAINING, &remaining), TAG, "remaining");
    ESP_RETURN_ON_ERROR(gauge_word(GAUGE_DESIGN, &design), TAG, "design");
    *out = (bsp_gauge_t){
        .voltage_mv = voltage,
        .current_ma10 = (int16_t)current,
        .remaining_mah10 = remaining,
        .design_mah10 = design,
    };
    return ESP_OK;
}
