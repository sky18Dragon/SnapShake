#include "card_stubs.h"
#include "bsp_sd.h"
#include "bsp_epd.h"
#include "bsp_pins.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static bool inserted, powered, idle, bus, mounted, settled;
static int mount_error, unmount_error;
static sdmmc_card_t token;
int gpio_config(const gpio_config_t *cfg)
{
    if (cfg->mode == GPIO_MODE_OUTPUT) assert(cfg->pin_bit_mask == (1ULL << BSP_PIN_SD_CS));
    else assert(cfg->pin_bit_mask == (1ULL << BSP_PIN_SD_DET) && cfg->pull_up_en);
    return ESP_OK;
}
int gpio_get_level(int pin) { assert(pin == BSP_PIN_SD_DET); return !inserted; }
int gpio_set_level(int pin, int level)
{
    assert(!mounted);
    if (pin == BSP_PIN_SD_CS) idle = level;
    else {
        assert(pin == BSP_PIN_SD_PWR && bus && idle);
        powered = level;
        settled = false;
    }
    return ESP_OK;
}
void vTaskDelay(int delay) { assert(delay > 0 && powered); settled = true; }
int bsp_epd_bus_init(void) { assert(!mounted); bus = idle = true; return ESP_OK; }
int esp_vfs_fat_sdspi_mount(const char *root, const sdmmc_host_t *host, const sdspi_device_config_t *device,
                            const esp_vfs_fat_mount_config_t *cfg, sdmmc_card_t **card)
{
    assert(host->slot == SPI2_HOST && device->host_id == SPI2_HOST && device->gpio_cs == BSP_PIN_SD_CS);
    assert(!strcmp(root, BSP_SD_ROOT) && !cfg->format_if_mount_failed && settled && idle);
    idle = false;
    if (mount_error) return mount_error;
    *card = &token;
    mounted = true;
    return ESP_OK;
}
int esp_vfs_fat_sdcard_unmount(const char *root, sdmmc_card_t *card)
{
    assert(!strcmp(root, BSP_SD_ROOT) && card == &token && mounted && powered);
    mounted = false;
    return unmount_error;
}
int main(void)
{
    assert(bsp_sd_mount() == ESP_ERR_NOT_FOUND && !bus && !powered);
    inserted = true;
    mount_error = ESP_FAIL;
    assert(bsp_sd_mount() == ESP_FAIL && !powered && idle);
    mount_error = ESP_OK;
    for (int i = 0; i < 3; ++i) {
        assert(bsp_sd_mount() == ESP_OK && powered && mounted);
        assert(bsp_sd_mount() == ESP_ERR_INVALID_STATE);
        unmount_error = i == 1 ? ESP_FAIL : ESP_OK;
        assert(bsp_sd_unmount() == unmount_error && !powered && idle && !mounted);
    }
    puts("card power, CS, mount failures and reuse PASSED");
}
