#pragma once
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
typedef int esp_err_t;
typedef int nvs_handle_t;
enum { ESP_OK, ESP_FAIL, ESP_ERR_TIMEOUT, NVS_READONLY, NVS_READWRITE };
#define RTC_DATA_ATTR
#define ESP_LOGI(tag, ...) do { (void)(tag); if (0) printf(__VA_ARGS__); } while (0)
#define ESP_LOGE ESP_LOGI
#define ESP_LOGW ESP_LOGI
#define ESP_ERROR_CHECK(expr) assert((expr) == ESP_OK)
#define ESP_ERROR_CHECK_WITHOUT_ABORT ESP_ERROR_CHECK
#define ESP_RETURN_ON_ERROR(expr, ...) do { esp_err_t rc_ = (expr); if (rc_) return rc_; } while (0)
#define esp_err_to_name(e) ((e) ? "failed" : "ok")
#define pdMS_TO_TICKS(t) (t)
void vTaskDelay(uint32_t ms);
int64_t esp_timer_get_time(void);
esp_err_t codecraft_config_start(void);
esp_err_t nvs_open(const char *, int, nvs_handle_t *);
esp_err_t nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);
esp_err_t nvs_get_blob(nvs_handle_t, const char *, void *, size_t *);
esp_err_t nvs_set_blob(nvs_handle_t, const char *, const void *, size_t);

#include <stdlib.h>
#define MALLOC_CAP_SPIRAM 1
#define heap_caps_malloc(n,caps) malloc(n)

typedef void (*TaskHandle_t)(void *);
#define pdTRUE 1
#define pdPASS 1
#define portMAX_DELAY UINT32_MAX
int xTaskCreate(TaskHandle_t fn, const char *, int, void *, int, TaskHandle_t *);
uint32_t ulTaskNotifyTake(int clear, uint32_t timeout);
void xTaskNotifyGive(TaskHandle_t fn);
void vTaskDelete(void *);
