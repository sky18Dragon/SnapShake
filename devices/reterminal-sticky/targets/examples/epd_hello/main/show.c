#include "show.h"

#include <string.h>

#include "bsp_epd.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "show";

_Static_assert(SNAP_MONO_BYTES == BSP_EPD_FRAME_BYTES, "mono frame layout");
_Static_assert(SNAP_GRAY4_BYTES == BSP_EPD_GRAY4_FRAME_BYTES, "gray4 frame layout");

/* Chosen on the device: "pushing" in the prototype. */
static const snap_develop_params_t DEVELOP = {.steps = 12, .band_pct = 20, .grain_pct = 60, .grain_px = 1};

typedef struct {
    uint8_t *mono;
    uint8_t *previous;
    uint8_t *gray4;
    uint8_t *plan;
    uint8_t *tones;
    snap_work_t *work;
} buffers_t;

static buffers_t s_buffers;
static bool s_ready;

static int elapsed_ms(int64_t since)
{
    return (int)((esp_timer_get_time() - since) / 1000);
}

static esp_err_t allocate(void)
{
    buffers_t *b = &s_buffers;
    b->mono = heap_caps_malloc(SNAP_MONO_BYTES, MALLOC_CAP_SPIRAM);
    b->previous = heap_caps_malloc(SNAP_MONO_BYTES, MALLOC_CAP_SPIRAM);
    b->gray4 = heap_caps_malloc(SNAP_GRAY4_BYTES, MALLOC_CAP_SPIRAM);
    b->plan = heap_caps_malloc(SNAP_PHOTO_PIXELS, MALLOC_CAP_SPIRAM);
    b->tones = heap_caps_malloc(SNAP_PHOTO_PIXELS, MALLOC_CAP_SPIRAM);
    b->work = heap_caps_malloc(sizeof(snap_work_t), MALLOC_CAP_INTERNAL);
    const bool ok = b->mono && b->previous && b->gray4 && b->plan && b->tones && b->work;
    return ok ? ESP_OK : ESP_ERR_NO_MEM;
}

static esp_err_t prepare(const snap_image_t *photo)
{
    const buffers_t *b = &s_buffers;
    const int64_t start = esp_timer_get_time();
    const bool ok = snap_develop_plan(photo, &DEVELOP, b->plan, b->work) &&
                    snap_dither(photo, 4, b->tones, b->work);
    ESP_RETURN_ON_FALSE(ok, ESP_ERR_INVALID_ARG, TAG, "photo rejected");
    snap_render_gray4(photo, b->tones, b->gray4);
    memset(b->mono, 0xFF, SNAP_MONO_BYTES);
    ESP_LOGI(TAG, "prepared %dx%d in %d ms", photo->width, photo->height, elapsed_ms(start));
    return ESP_OK;
}

static esp_err_t develop(const snap_image_t *photo)
{
    const buffers_t *b = &s_buffers;
    const int steps = DEVELOP.steps;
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

esp_err_t show_develop(const snap_image_t *photo)
{
    if (!s_ready) {
        if (!s_buffers.mono) ESP_RETURN_ON_ERROR(allocate(), TAG, "buffers");
        ESP_RETURN_ON_ERROR(bsp_epd_init(), TAG, "display");
        s_ready = true;
    }
    ESP_RETURN_ON_ERROR(prepare(photo), TAG, "prepare");
    ESP_RETURN_ON_ERROR(bsp_epd_update(s_buffers.mono, NULL, true), TAG, "clear to white");
    const esp_err_t developed = develop(photo);
    const esp_err_t ended = bsp_epd_sequence_end();
    ESP_RETURN_ON_ERROR(developed, TAG, "develop");
    return ended;
}

esp_err_t show_fix(void)
{
    ESP_RETURN_ON_FALSE(s_ready, ESP_ERR_INVALID_STATE, TAG, "nothing developed");
    return bsp_epd_update_gray4(s_buffers.gray4);
}
