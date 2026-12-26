/*
 * reTerminal Sticky fuel gauge (BQ27220, I2C1 0x55).
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The gauge on this board counts in tenths: it reports a design capacity of
 * 7500 for the 750 mAh battery (read on one device, 2026-12-26). */
typedef struct {
    int voltage_mv;
    int current_ma10;    /* 0.1 mA, negative while discharging */
    int remaining_mah10; /* 0.1 mAh */
    int design_mah10;
} bsp_gauge_t;

/* Task context, one caller at a time. */
esp_err_t bsp_gauge_read(bsp_gauge_t *out);

#ifdef __cplusplus
}
#endif
