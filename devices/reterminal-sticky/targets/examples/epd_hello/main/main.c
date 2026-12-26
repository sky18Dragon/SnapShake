/* SnapShake milestone 1: play the bottom-up develop animation on built-in
 * test photos and log how long every refresh takes.
 *
 * Top key: play again. Up: next preset. Down: next photo.
 * The squares in the white border count the preset, starting at 1. */
#include "snapshake_core.h"

#include <string.h>

#include "bsp_button.h"
#include "bsp_epd.h"
#include "bsp_power.h"
#include "codecraft_config.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "snapshake";

/* Stands in for "wait until the device rests" until the IMU is added. */
#define FIX_DELAY_MS 1000

_Static_assert(SNAP_MONO_BYTES == BSP_EPD_FRAME_BYTES, "mono frame layout");
_Static_assert(SNAP_GRAY4_BYTES == BSP_EPD_GRAY4_FRAME_BYTES, "gray4 frame layout");

extern const uint8_t portrait_start[] asm("_binary_test_portrait_pgm_start");
extern const uint8_t portrait_end[] asm("_binary_test_portrait_pgm_end");
extern const uint8_t landscape_start[] asm("_binary_test_landscape_pgm_start");
extern const uint8_t landscape_end[] asm("_binary_test_landscape_pgm_end");

/* Same values as the prototype's presets; the panel sets the pace. */
static const struct {
    const char *name;
    snap_develop_params_t params;
} PRESETS[] = {
    {"soft",       {.steps = 14, .band_pct = 100, .grain_pct = 35, .grain_px = 1}},
    {"default",    {.steps = 12, .band_pct = 55,  .grain_pct = 45, .grain_px = 1}},
    {"pushing",    {.steps = 12, .band_pct = 20,  .grain_pct = 60, .grain_px = 1}},
    {"coarse",     {.steps = 12, .band_pct = 70,  .grain_pct = 80, .grain_px = 3}},
    {"slow panel", {.steps = 7,  .band_pct = 80,  .grain_pct = 45, .grain_px = 1}},
};
#define PRESET_COUNT (sizeof(PRESETS) / sizeof(PRESETS[0]))
#define PHOTO_COUNT  2

typedef struct {
    uint8_t *mono;
    uint8_t *previous;
    uint8_t *gray4;
    uint8_t *plan;
    uint8_t *tones;
    snap_work_t *work;
} buffers_t;

static int elapsed_ms(int64_t since)
{
    return (int)((esp_timer_get_time() - since) / 1000);
}

static esp_err_t allocate(buffers_t *b)
{
    b->mono = heap_caps_malloc(SNAP_MONO_BYTES, MALLOC_CAP_SPIRAM);
    b->previous = heap_caps_malloc(SNAP_MONO_BYTES, MALLOC_CAP_SPIRAM);
    b->gray4 = heap_caps_malloc(SNAP_GRAY4_BYTES, MALLOC_CAP_SPIRAM);
    b->plan = heap_caps_malloc(SNAP_PHOTO_PIXELS, MALLOC_CAP_SPIRAM);
    b->tones = heap_caps_malloc(SNAP_PHOTO_PIXELS, MALLOC_CAP_SPIRAM);
    b->work = heap_caps_malloc(sizeof(snap_work_t), MALLOC_CAP_INTERNAL);
    const bool ok = b->mono && b->previous && b->gray4 && b->plan && b->tones && b->work;
    return ok ? ESP_OK : ESP_ERR_NO_MEM;
}

static esp_err_t prepare(const snap_image_t *photo, size_t preset, const buffers_t *b)
{
    const int64_t start = esp_timer_get_time();
    const bool ok = snap_develop_plan(photo, &PRESETS[preset].params, b->plan, b->work) &&
                    snap_dither(photo, 4, b->tones, b->work);
    ESP_RETURN_ON_FALSE(ok, ESP_ERR_INVALID_ARG, TAG, "photo or preset rejected");
    snap_render_gray4(photo, b->tones, b->gray4);
    snap_mark_gray4(b->gray4, (int)preset + 1);
    memset(b->mono, 0xFF, SNAP_MONO_BYTES);
    snap_mark_mono(b->mono, (int)preset + 1);
    ESP_LOGI(TAG, "prepared %dx%d in %d ms", photo->width, photo->height, elapsed_ms(start));
    return ESP_OK;
}

static esp_err_t develop(const snap_image_t *photo, int steps, const buffers_t *b)
{
    const int64_t start = esp_timer_get_time();
    int slowest = 0;
    for (int step = 1; step <= steps; step++) {
        const int64_t step_start = esp_timer_get_time();
        memcpy(b->previous, b->mono, SNAP_MONO_BYTES);
        const int changed = snap_develop_step(photo, b->plan, step, b->mono);
        if (changed == 0) continue;
        const int render_ms = elapsed_ms(step_start);
        ESP_RETURN_ON_ERROR(bsp_epd_sequence_step(b->mono, b->previous), TAG, "step %d", step);
        const int total_ms = elapsed_ms(step_start);
        if (total_ms > slowest) slowest = total_ms;
        ESP_LOGI(TAG, "step %d/%d: %d ms (render %d ms), %d px", step, steps, total_ms, render_ms, changed);
    }
    const int total_ms = elapsed_ms(start);
    ESP_LOGI(TAG, "develop: %d ms, average %d ms, slowest %d ms", total_ms, total_ms / steps, slowest);
    return ESP_OK;
}

static esp_err_t play(const snap_image_t *photo, size_t preset, const buffers_t *b)
{
    ESP_LOGI(TAG, "play preset %u (%s)", (unsigned)preset + 1, PRESETS[preset].name);
    ESP_RETURN_ON_ERROR(prepare(photo, preset, b), TAG, "prepare");
    ESP_RETURN_ON_ERROR(bsp_epd_update(b->mono, NULL, true), TAG, "clear to white");
    const esp_err_t developed = develop(photo, PRESETS[preset].params.steps, b);
    const esp_err_t ended = bsp_epd_sequence_end();
    ESP_RETURN_ON_ERROR(developed, TAG, "develop");
    ESP_RETURN_ON_ERROR(ended, TAG, "panel supply off");
    vTaskDelay(pdMS_TO_TICKS(FIX_DELAY_MS));
    return bsp_epd_update_gray4(b->gray4);
}

static void on_button(bsp_button_id_t id, bool pressed, void *arg)
{
    if (pressed) xQueueSend((QueueHandle_t)arg, &id, 0);
}

void app_main(void)
{
    ESP_ERROR_CHECK(bsp_power_hold());
    ESP_ERROR_CHECK(codecraft_config_start());

    snap_image_t photos[PHOTO_COUNT];
    const bool parsed = snap_pgm_parse(portrait_start, portrait_end - portrait_start, &photos[0]) &&
                        snap_pgm_parse(landscape_start, landscape_end - landscape_start, &photos[1]);
    ESP_ERROR_CHECK(parsed ? ESP_OK : ESP_ERR_INVALID_SIZE);
    buffers_t buffers;
    ESP_ERROR_CHECK(allocate(&buffers));

    const esp_err_t panel = bsp_epd_init();
    if (panel != ESP_OK) {
        /* Do not restart in a loop: an unsupported panel must stay untouched. */
        ESP_LOGE(TAG, "display unavailable: %s", esp_err_to_name(panel));
        return;
    }
    QueueHandle_t keys = xQueueCreate(1, sizeof(bsp_button_id_t));
    ESP_ERROR_CHECK(keys ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(bsp_button_init(on_button, keys));

    size_t preset = 0, photo = 0;
    for (;;) {
        const esp_err_t err = play(&photos[photo], preset, &buffers);
        ESP_LOGI(TAG, "%s; waiting for a key", err == ESP_OK ? "done" : esp_err_to_name(err));
        xQueueReset(keys);  /* ignore presses made during playback */
        bsp_button_id_t key;
        xQueueReceive(keys, &key, portMAX_DELAY);
        if (key == BSP_BUTTON_UP) preset = (preset + 1) % PRESET_COUNT;
        if (key == BSP_BUTTON_DOWN) photo = (photo + 1) % PHOTO_COUNT;
    }
}
