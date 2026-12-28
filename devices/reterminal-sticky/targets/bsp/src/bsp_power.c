/*
 * Power latch (schematic page 6, U3 74AHC1G79): a rising edge on LOCK copies
 * HOLD to the regulator enable, so HOLD goes high first. Latch order, held
 * pins and settle time follow BabyWeek board_power.cpp (MIT, d48474d).
 */
#include "bsp_power.h"
#include "bsp_pins.h"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bsp_power";

#define POWER_SETTLE_MS  100
#define KEY_POLL_MS      20
#define KEY_DEBOUNCE_MS  60
#define LOG_FLUSH_MS     20
#define KEY_PINS         (1ULL << BSP_PIN_KEY_AI | 1ULL << BSP_PIN_KEY_UP | 1ULL << BSP_PIN_KEY_DOWN)
#define WAKE_PINS        (KEY_PINS | 1ULL << BSP_PIN_IMU_INT)

/* Levels to keep in deep sleep; the latch must stay high or power is lost. */
static const struct { gpio_num_t pin; uint8_t level; } SLEEP_PINS[] = {
    {BSP_PIN_POWER_HOLD, 1}, {BSP_PIN_POWER_LOCK, 1}, {BSP_PIN_EPD_EN, 0},  {BSP_PIN_TOUCH_PWR, 0},
    {BSP_PIN_TOUCH_RST, 0},  {BSP_PIN_PDM_EN, 0},     {BSP_PIN_SD_PWR, 0},  {BSP_PIN_BUZZER, 0},
};
#define SLEEP_PIN_COUNT (sizeof(SLEEP_PINS) / sizeof(SLEEP_PINS[0]))

static esp_err_t drive(gpio_num_t pin, uint32_t level)
{
    const gpio_config_t out = {.pin_bit_mask = 1ULL << pin, .mode = GPIO_MODE_OUTPUT};
    esp_err_t err = gpio_set_level(pin, level);
    if (err == ESP_OK) err = gpio_config(&out);
    return err;
}

esp_err_t bsp_power_hold(void)
{
    const bool slept = bsp_power_wake_source() != BSP_WAKE_RESET;
    /* Set the levels first, then release the pads, so nothing glitches. */
    ESP_RETURN_ON_ERROR(drive(BSP_PIN_POWER_HOLD, 1), TAG, "hold");
    ESP_RETURN_ON_ERROR(drive(BSP_PIN_POWER_LOCK, 1), TAG, "lock");
    gpio_deep_sleep_hold_dis();
    for (size_t i = 0; i < SLEEP_PIN_COUNT; i++) {
        ESP_RETURN_ON_ERROR(gpio_hold_dis(SLEEP_PINS[i].pin), TAG, "release GPIO%d", SLEEP_PINS[i].pin);
    }
    if (!slept) vTaskDelay(pdMS_TO_TICKS(POWER_SETTLE_MS));
    return ESP_OK;
}

bsp_wake_t bsp_power_wake_source(void)
{
    const uint32_t causes = esp_sleep_get_wakeup_causes();
    if (causes & BIT(ESP_SLEEP_WAKEUP_EXT1)) {
        const uint64_t pins = esp_sleep_get_ext1_wakeup_status();
        if (pins & (1ULL << BSP_PIN_KEY_AI)) return BSP_WAKE_KEY;
        if (pins & (1ULL << BSP_PIN_KEY_DOWN)) return BSP_WAKE_DOWN_KEY;
        if (pins & (1ULL << BSP_PIN_KEY_UP)) return BSP_WAKE_UP_KEY;
        return BSP_WAKE_MOTION;
    }
    return causes & BIT(ESP_SLEEP_WAKEUP_TIMER) ? BSP_WAKE_TIMER : BSP_WAKE_RESET;
}

static void wait_for_key_release(void)
{
    while (!gpio_get_level(BSP_PIN_KEY_AI) || !gpio_get_level(BSP_PIN_KEY_UP) ||
           !gpio_get_level(BSP_PIN_KEY_DOWN)) vTaskDelay(pdMS_TO_TICKS(KEY_POLL_MS));
    vTaskDelay(pdMS_TO_TICKS(KEY_DEBOUNCE_MS));
}

_Noreturn void bsp_power_sleep(bool on_motion, uint32_t timer_s)
{
    /* ESP-IDF holds these pull-ups through deep sleep. */
    const gpio_config_t in = {.pin_bit_mask = WAKE_PINS, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    ESP_ERROR_CHECK(gpio_config(&in));
    for (size_t i = 0; i < SLEEP_PIN_COUNT; i++) {
        ESP_ERROR_CHECK(drive(SLEEP_PINS[i].pin, SLEEP_PINS[i].level));
        ESP_ERROR_CHECK(gpio_hold_en(SLEEP_PINS[i].pin));
    }
    gpio_deep_sleep_hold_en();
    wait_for_key_release();

    uint64_t wake_pins = KEY_PINS;
    if (on_motion) wake_pins |= 1ULL << BSP_PIN_IMU_INT;
    ESP_ERROR_CHECK(esp_sleep_enable_ext1_wakeup_io(wake_pins, ESP_EXT1_WAKEUP_ANY_LOW));
    if (timer_s) ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(timer_s * 1000000ULL));
    ESP_LOGI(TAG, "sleep, shake wake-up %s", on_motion ? "on" : "off");
    vTaskDelay(pdMS_TO_TICKS(LOG_FLUSH_MS));
    esp_deep_sleep_start();
}
