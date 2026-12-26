/*
 * Register values follow ST's lsm6ds3tr_c_reg.h. The interrupt is active low
 * and open drain because the BQ27220 gauge shares the line (schematic pages 6
 * and 9: R70 pulls it up, the gauge can only pull it down through D29).
 */
#include "bsp_imu.h"
#include "bsp_i2c1.h"
#include "bsp_pins.h"

#include <stddef.h>
#include <stdint.h>

#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bsp_imu";

#define IMU_TIMEOUT_MS   50
#define IMU_ID           0x6A
#define IMU_G_PER_LSB    0.000244f  /* 8 g range */
#define IMU_SETTLE_MS    200        /* about five samples at 26 Hz */

#define REG_WHO_AM_I     0x0F
#define REG_CTRL1_XL     0x10
#define REG_CTRL2_G      0x11
#define REG_CTRL3_C      0x12
#define REG_CTRL6_C      0x15
#define REG_WAKE_UP_SRC  0x1B
#define REG_OUTX_L_XL    0x28
#define REG_TAP_CFG      0x58
#define REG_WAKE_UP_THS  0x5B
#define REG_WAKE_UP_DUR  0x5C
#define REG_MD1_CFG      0x5E

#define CTRL1_104HZ_8G   0x4C
#define CTRL1_26HZ_8G    0x2C
#define CTRL3_SHARED_INT 0x74  /* BDU, active low, open drain, address increment */
#define CTRL6_LOW_POWER  0x10
#define TAP_CFG_LATCHED  0x81  /* interrupts on, latched, slope filter */
#define WAKE_THRESHOLD   3     /* 0.125 g each at 8 g; compared with half the change between samples */
#define MD1_WAKE_UP      0x20
#define SRC_WAKE_UP      0x08

typedef struct { uint8_t reg, value; } setting_t;

static i2c_master_dev_handle_t s_imu;

static esp_err_t imu_read(uint8_t reg, uint8_t *data, size_t len)
{
    ESP_RETURN_ON_FALSE(s_imu, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    return i2c_master_transmit_receive(s_imu, &reg, 1, data, len, IMU_TIMEOUT_MS);
}

static esp_err_t imu_apply(const setting_t *settings, size_t count)
{
    ESP_RETURN_ON_FALSE(s_imu, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    for (size_t i = 0; i < count; i++) {
        const uint8_t bytes[] = {settings[i].reg, settings[i].value};
        ESP_RETURN_ON_ERROR(i2c_master_transmit(s_imu, bytes, sizeof(bytes), IMU_TIMEOUT_MS), TAG,
                            "write 0x%02X", settings[i].reg);
    }
    return ESP_OK;
}

esp_err_t bsp_imu_init(void)
{
    if (s_imu) return ESP_OK;
    ESP_RETURN_ON_ERROR(bsp_i2c1_add(BSP_I2C_ADDR_IMU, &s_imu), TAG, "add");
    uint8_t id = 0;
    esp_err_t err = imu_read(REG_WHO_AM_I, &id, 1);
    if (err == ESP_OK && id != IMU_ID) err = ESP_ERR_NOT_FOUND;
    if (err != ESP_OK) {
        i2c_master_bus_rm_device(s_imu);
        s_imu = NULL;
        ESP_LOGE(TAG, "no IMU (id 0x%02X): %s", id, esp_err_to_name(err));
    }
    return err;
}

esp_err_t bsp_imu_take_wake_event(bool *moved)
{
    uint8_t source;
    ESP_RETURN_ON_ERROR(imu_read(REG_WAKE_UP_SRC, &source, 1), TAG, "wake source");
    *moved = source & SRC_WAKE_UP;
    return ESP_OK;
}

esp_err_t bsp_imu_start_sampling(void)
{
    static const setting_t SETTINGS[] = {
        {REG_MD1_CFG, 0},
        {REG_CTRL3_C, CTRL3_SHARED_INT},
        {REG_CTRL6_C, 0},
        {REG_CTRL2_G, 0},
        {REG_CTRL1_XL, CTRL1_104HZ_8G},
    };
    return imu_apply(SETTINGS, sizeof(SETTINGS) / sizeof(SETTINGS[0]));
}

esp_err_t bsp_imu_read(float *x, float *y, float *z)
{
    uint8_t raw[6];
    ESP_RETURN_ON_ERROR(imu_read(REG_OUTX_L_XL, raw, sizeof(raw)), TAG, "acceleration");
    float *const out[] = {x, y, z};
    for (int i = 0; i < 3; i++) {
        *out[i] = (int16_t)(raw[2 * i] | raw[2 * i + 1] << 8) * IMU_G_PER_LSB;
    }
    return ESP_OK;
}

esp_err_t bsp_imu_stop(void)
{
    static const setting_t SETTINGS[] = {{REG_MD1_CFG, 0}, {REG_CTRL1_XL, 0}};
    return imu_apply(SETTINGS, sizeof(SETTINGS) / sizeof(SETTINGS[0]));
}

esp_err_t bsp_imu_arm_wake(void)
{
    static const setting_t SETTINGS[] = {
        {REG_MD1_CFG, 0},
        {REG_CTRL3_C, CTRL3_SHARED_INT},
        {REG_CTRL6_C, CTRL6_LOW_POWER},
        {REG_CTRL2_G, 0},
        {REG_CTRL1_XL, CTRL1_26HZ_8G},
        {REG_WAKE_UP_DUR, 0},
        {REG_WAKE_UP_THS, WAKE_THRESHOLD},
        {REG_TAP_CFG, TAP_CFG_LATCHED},
    };
    static const setting_t ROUTE = {REG_MD1_CFG, MD1_WAKE_UP};
    ESP_RETURN_ON_ERROR(imu_apply(SETTINGS, sizeof(SETTINGS) / sizeof(SETTINGS[0])), TAG, "arm");
    vTaskDelay(pdMS_TO_TICKS(IMU_SETTLE_MS));
    bool ignored;
    ESP_RETURN_ON_ERROR(bsp_imu_take_wake_event(&ignored), TAG, "clear");
    return imu_apply(&ROUTE, 1);
}
