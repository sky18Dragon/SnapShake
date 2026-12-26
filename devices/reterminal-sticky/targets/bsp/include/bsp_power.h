/*
 * reTerminal Sticky power latch.
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Latch the main 3.3 V rail on. Call first in app_main: on battery the rail
 * otherwise drops as soon as the power key is released. Safe to repeat. */
esp_err_t bsp_power_hold(void);

#ifdef __cplusplus
}
#endif
