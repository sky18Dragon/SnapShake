/*
 * reTerminal Sticky fuel gauge (BQ27220, I2C1 0x55).
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int voltage_mv;
    int current_ma;    /* negative while discharging */
    int remaining_mah;
} bsp_gauge_t;

/* Task context, one caller at a time. */
esp_err_t bsp_gauge_read(bsp_gauge_t *out);

#ifdef __cplusplus
}
#endif
