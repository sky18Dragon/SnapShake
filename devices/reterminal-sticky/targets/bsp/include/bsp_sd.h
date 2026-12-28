#pragma once
#include <stdbool.h>
#include "esp_err.h"

#define BSP_SD_ROOT "/tf"

/* Main task only. Wait for any e-paper worker before mounting. */
bool bsp_sd_present(void);
esp_err_t bsp_sd_mount(void);
esp_err_t bsp_sd_unmount(void);
