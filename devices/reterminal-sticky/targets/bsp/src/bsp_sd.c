#include "bsp_sd.h"
#include "bsp_epd.h"
#include "bsp_pins.h"
#include "driver/gpio.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static sdmmc_card_t *card;

bool bsp_sd_present(void)
{
    const gpio_config_t detect = {.pin_bit_mask = 1ULL << BSP_PIN_SD_DET,
                                  .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    return gpio_config(&detect) == ESP_OK && gpio_get_level(BSP_PIN_SD_DET) == 0;
}

static esp_err_t power_off(void)
{
    /* The SSD1677 misses commands if GPIO8 floats, even with the card off. */
    const gpio_config_t idle = {.pin_bit_mask = 1ULL << BSP_PIN_SD_CS, .mode = GPIO_MODE_OUTPUT};
    esp_err_t cs = gpio_set_level(BSP_PIN_SD_CS, 1);
    esp_err_t output = gpio_config(&idle);
    esp_err_t power = gpio_set_level(BSP_PIN_SD_PWR, 0);
    return cs != ESP_OK ? cs : output != ESP_OK ? output : power;
}

esp_err_t bsp_sd_mount(void)
{
    if (card) return ESP_ERR_INVALID_STATE;
    if (!bsp_sd_present()) return ESP_ERR_NOT_FOUND;
    esp_err_t err = bsp_epd_bus_init();
    if (err != ESP_OK) return err;
    err = gpio_set_level(BSP_PIN_SD_PWR, 1);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(50));
        sdmmc_host_t host = SDSPI_HOST_DEFAULT();
        host.slot = SPI2_HOST;
        sdspi_device_config_t device = SDSPI_DEVICE_CONFIG_DEFAULT();
        device.host_id = SPI2_HOST;
        device.gpio_cs = BSP_PIN_SD_CS;
        const esp_vfs_fat_mount_config_t config = {.format_if_mount_failed = false, .max_files = 3};
        err = esp_vfs_fat_sdspi_mount(BSP_SD_ROOT, &host, &device, &config, &card);
    }
    if (err != ESP_OK) power_off();
    return err;
}

esp_err_t bsp_sd_unmount(void)
{
    if (!card) return ESP_ERR_INVALID_STATE;
    esp_err_t err = esp_vfs_fat_sdcard_unmount(BSP_SD_ROOT, card);
    card = NULL;
    esp_err_t off = power_off();
    return err != ESP_OK ? err : off;
}
