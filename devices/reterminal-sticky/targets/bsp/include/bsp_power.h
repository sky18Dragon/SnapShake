/*
 * reTerminal Sticky power latch and deep sleep.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BSP_WAKE_RESET,   /* power-on, reset or crash */
    BSP_WAKE_KEY,     /* top key */
    BSP_WAKE_MOTION,  /* shared interrupt line; ask the IMU whether it moved */
    BSP_WAKE_TIMER,
    BSP_WAKE_UP_KEY,
    BSP_WAKE_DOWN_KEY,
} bsp_wake_t;

/* Latch the main 3.3 V rail on and release the pins held during deep sleep.
 * Call first in app_main: on battery the rail otherwise drops as soon as the
 * power key is released. Safe to repeat. */
esp_err_t bsp_power_hold(void);

/* Why the chip started. If the key and motion both woke it, the key wins. */
bsp_wake_t bsp_power_wake_source(void);

/* Switch off display, touch, microphone and microSD, keep the rail latched
 * and enter deep sleep. Waits for all keys to be released first. Keys
 * always wake, a low interrupt line only if `on_motion`; a line that is
 * already low wakes at once, so arm the IMU first. timer_s 0 = no timer. */
_Noreturn void bsp_power_sleep(bool on_motion, uint32_t timer_s);

#ifdef __cplusplus
}
#endif
