/*
 * reTerminal Sticky IMU (LSM6DS3TR-C, I2C1 0x6A): accelerometer samples and
 * wake-on-motion. Task context only, one caller at a time.
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Check the chip ID. Leaves the chip's settings and
 * any pending wake event untouched. Repeating it is a no-op. */
esp_err_t bsp_imu_init(void);

/* Read and clear the wake event. *moved is false if something else pulled the
 * shared interrupt line (the fuel gauge is wired to it too). */
esp_err_t bsp_imu_take_wake_event(bool *moved);

/* Sample at 104 Hz, 8 g range, interrupt off. */
esp_err_t bsp_imu_start_sampling(void);

/* Latest acceleration in g, gravity included. */
esp_err_t bsp_imu_read(float *x, float *y, float *z);

/* Power the accelerometer down, interrupt off. */
esp_err_t bsp_imu_stop(void);

/* Low-power motion detection on the interrupt line, for deep sleep. Returns
 * once the line has stayed idle for 0.1 s, after about 0.3 s when at rest.
 * ESP_ERR_TIMEOUT: still moving after about 2 s. ESP_ERR_INVALID_STATE:
 * another chip holds the shared line low. Detection is off after an error. */
esp_err_t bsp_imu_arm_wake(void);

#ifdef __cplusplus
}
#endif
