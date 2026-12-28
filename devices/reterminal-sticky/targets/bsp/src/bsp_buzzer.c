/* PWM drive as in BabyWeek sticky_buzzer.cpp (MIT, d48474d). */
#include "bsp_buzzer.h"
#include "bsp_pins.h"

#include <stdbool.h>

#include "driver/ledc.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bsp_buzzer";

#define BUZZER_MODE    LEDC_LOW_SPEED_MODE
#define BUZZER_TIMER   LEDC_TIMER_0
#define BUZZER_CHANNEL LEDC_CHANNEL_0
#define BUZZER_START_HZ 2000
#define BUZZER_DUTY    160  /* of 1024 */

static esp_err_t buzzer_init(void)
{
    static bool s_ready;
    if (s_ready) return ESP_OK;
    const ledc_timer_config_t timer = {
        .speed_mode = BUZZER_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = BUZZER_TIMER,
        .freq_hz = BUZZER_START_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    const ledc_channel_config_t channel = {
        .gpio_num = BSP_PIN_BUZZER,
        .speed_mode = BUZZER_MODE,
        .channel = BUZZER_CHANNEL,
        .timer_sel = BUZZER_TIMER,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "timer");
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), TAG, "channel");
    s_ready = true;
    return ESP_OK;
}

esp_err_t bsp_buzzer_tone(uint32_t hz, uint32_t ms)
{
    ESP_RETURN_ON_ERROR(buzzer_init(), TAG, "init");
    ESP_RETURN_ON_ERROR(ledc_set_freq(BUZZER_MODE, BUZZER_TIMER, hz), TAG, "frequency");
    ESP_RETURN_ON_ERROR(ledc_set_duty(BUZZER_MODE, BUZZER_CHANNEL, BUZZER_DUTY), TAG, "duty");
    ESP_RETURN_ON_ERROR(ledc_update_duty(BUZZER_MODE, BUZZER_CHANNEL), TAG, "start");
    vTaskDelay(pdMS_TO_TICKS(ms));
    return ledc_stop(BUZZER_MODE, BUZZER_CHANNEL, 0);
}
