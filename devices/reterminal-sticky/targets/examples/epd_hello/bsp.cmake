# Copyright (c) 2026 CodeCraft AI Hardware contributors.
# SPDX-License-Identifier: Apache-2.0
# Native composition for this example; no implicit all-peripheral fallback.
set(CODECRAFT_BSP_SOURCES
    "src/bsp_button.c"
    "src/bsp_buzzer.c"
    "src/bsp_epd.c"
    "src/bsp_gauge.c"
    "src/bsp_i2c1.c"
    "src/bsp_imu.c"
    "src/bsp_power.c"
    "src/bsp_sd.c"
)
set(CODECRAFT_BSP_REQUIRES codecraft_config
    esp_driver_gpio
    esp_driver_i2c
    esp_driver_ledc
    esp_driver_spi
    esp_hw_support
    esp_timer
    fatfs
    esp_driver_sdspi
    freertos
    log
)
