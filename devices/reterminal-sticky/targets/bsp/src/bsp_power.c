/*
 * reTerminal Sticky power latch (schematic page 6, U3 74AHC1G79): a rising
 * edge on LOCK copies HOLD to the regulator enable, so HOLD goes high first.
 * Pin order and settle time follow BabyWeek board_power.cpp (MIT, d48474d).
 */
#include "bsp_power.h"
#include "bsp_pins.h"

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define POWER_SETTLE_MS 100

esp_err_t bsp_power_hold(void)
{
    const gpio_config_t out = {
        .pin_bit_mask = 1ULL << BSP_PIN_POWER_HOLD | 1ULL << BSP_PIN_POWER_LOCK,
        .mode = GPIO_MODE_OUTPUT,
    };
    esp_err_t err = gpio_config(&out);
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_POWER_HOLD, 1);
    if (err == ESP_OK) err = gpio_set_level(BSP_PIN_POWER_LOCK, 1);
    if (err == ESP_OK) vTaskDelay(pdMS_TO_TICKS(POWER_SETTLE_MS));
    return err;
}
