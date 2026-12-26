/*
 * reTerminal Sticky sensor bus I2C1, shared by the IMU, fuel gauge, clock and
 * SHT40.
 */
#pragma once

#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Add a 400 kHz device, creating the bus on first use. Call from one task. */
esp_err_t bsp_i2c1_add(uint8_t address, i2c_master_dev_handle_t *device);

#ifdef __cplusplus
}
#endif
