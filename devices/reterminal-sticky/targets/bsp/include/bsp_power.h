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
} bsp_wake_t;

/* Latch the main 3.3 V rail on and release the pins held during deep sleep.
 * Call first in app_main: on battery the rail otherwise drops as soon as the
 * power key is released. Safe to repeat. */
esp_err_t bsp_power_hold(void);

/* Why the chip started. If the key and motion both woke it, the key wins. */
bsp_wake_t bsp_power_wake_source(void);

/* Switch off display, touch, microphone and microSD, keep the rail latched
 * and enter deep sleep. Waits for the top key to be released first. The key
 * always wakes; motion only if `on_motion` and the interrupt line is idle,
 * otherwise a stuck line would wake the chip forever. timer_s 0 = no timer;
 * a busy line adds a ten-minute timer so motion wake-up can be retried. */
_Noreturn void bsp_power_sleep(bool on_motion, uint32_t timer_s);

#ifdef __cplusplus
}
#endif
