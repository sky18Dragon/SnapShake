/*
 * reTerminal Sticky buzzer.
 */
#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Play one tone; blocks for its duration. Task context, one caller at a time. */
esp_err_t bsp_buzzer_tone(uint32_t hz, uint32_t ms);

#ifdef __cplusplus
}
#endif
