#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
typedef int esp_err_t;
enum { ESP_OK, ESP_FAIL, ESP_ERR_NOT_FOUND, ESP_ERR_INVALID_STATE, SPI2_HOST,
       GPIO_MODE_INPUT, GPIO_MODE_OUTPUT, GPIO_PULLUP_ENABLE };
typedef struct { uint64_t pin_bit_mask; int mode, pull_up_en; } gpio_config_t;
typedef struct { int slot; } sdmmc_host_t;
typedef struct { int host_id, gpio_cs; } sdspi_device_config_t;
typedef struct { bool format_if_mount_failed; int max_files; } esp_vfs_fat_mount_config_t;
typedef int sdmmc_card_t;
#define SDSPI_HOST_DEFAULT() {0}
#define SDSPI_DEVICE_CONFIG_DEFAULT() {0}
#define pdMS_TO_TICKS(n) (n)
int gpio_config(const gpio_config_t *);
int gpio_get_level(int);
int gpio_set_level(int, int);
void vTaskDelay(int);
int esp_vfs_fat_sdspi_mount(const char *, const sdmmc_host_t *, const sdspi_device_config_t *,
                            const esp_vfs_fat_mount_config_t *, sdmmc_card_t **);
int esp_vfs_fat_sdcard_unmount(const char *, sdmmc_card_t *);
