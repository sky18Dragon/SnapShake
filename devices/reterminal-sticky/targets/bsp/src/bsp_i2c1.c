#include "bsp_i2c1.h"
#include "bsp_pins.h"

#include "esp_check.h"

static const char *TAG = "bsp_i2c1";

#define I2C1_HZ 400000

esp_err_t bsp_i2c1_add(uint8_t address, i2c_master_dev_handle_t *device)
{
    static i2c_master_bus_handle_t s_bus;
    if (!s_bus) {
        const i2c_master_bus_config_t bus = {
            .i2c_port = I2C_NUM_1,
            .sda_io_num = BSP_PIN_I2C1_SDA,
            .scl_io_num = BSP_PIN_I2C1_SCL,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus, &s_bus), TAG, "bus");
    }
    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = address,
        .scl_speed_hz = I2C1_HZ,
    };
    return i2c_master_bus_add_device(s_bus, &config, device);
}
