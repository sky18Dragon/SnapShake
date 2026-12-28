#include "show.h"

#include <stdlib.h>
#include <string.h>

#include "bsp_epd.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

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

#define WORKER_STACK 4096
#define WORKER_PRIO  5
#define WORKER_CORE  1

typedef esp_err_t (*refresh_t)(void);

static buffers_t s_buffers;
static bool s_ready;
static bool s_intro;
static SemaphoreHandle_t s_done;
static bool s_running;
static refresh_t s_refresh;
static esp_err_t s_result;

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
    if (!ok) {
        free(b->mono);
        free(b->previous);
        free(b->gray4);
        free(b->plan);
        free(b->tones);
        free(b->work);
        *b = (buffers_t){0};
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

/* Buffers and panel, on first use. */
static esp_err_t ready(void)
{
    if (s_ready) return ESP_OK;
    if (!s_done) s_done = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(s_done, ESP_ERR_NO_MEM, TAG, "semaphore");
    if (!s_buffers.work) ESP_RETURN_ON_ERROR(allocate(), TAG, "buffers");
    ESP_RETURN_ON_ERROR(bsp_epd_init(), TAG, "display");
    s_ready = true;
    return ESP_OK;
}

/* ---- Background refresh ---- */

static void worker(void *arg)
{
    (void)arg;
    s_result = s_refresh();
    xSemaphoreGive(s_done);
    vTaskDelete(NULL);
}

static void start_refresh(refresh_t refresh)
{
    s_refresh = refresh;
    s_running = xTaskCreatePinnedToCore(worker, "show", WORKER_STACK, NULL, WORKER_PRIO, NULL, WORKER_CORE) == pdPASS;
    if (!s_running) s_result = refresh();
}

static esp_err_t finish_refresh(void)
{
    if (s_running) xSemaphoreTake(s_done, portMAX_DELAY);
    s_running = false;
    return s_result;
}

static esp_err_t clear_panel(void) { return bsp_epd_update(s_buffers.mono, NULL, true); }

static esp_err_t draw_caption(void) { return bsp_epd_update_changed(s_buffers.mono, s_buffers.previous); }

/* ---- Photo ---- */

static esp_err_t prepare(const snap_image_t *photo, const snap_metadata_t *meta)
{
    const buffers_t *b = &s_buffers;
    const int64_t start = esp_timer_get_time();
    const bool ok = snap_develop_plan(photo, &DEVELOP, b->plan, b->work) &&
                    snap_dither(photo, 4, b->tones, b->work);
    ESP_RETURN_ON_FALSE(ok, ESP_ERR_INVALID_ARG, TAG, "photo rejected");
    snap_render_gray4(photo, b->tones, b->gray4);
    snap_render_label(photo, meta, b->gray4);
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

esp_err_t show_develop(const snap_image_t *photo, const snap_metadata_t *meta)
{
    show_wait();
    ESP_RETURN_ON_FALSE(snap_image_valid(photo), ESP_ERR_INVALID_ARG, TAG, "photo");
    ESP_RETURN_ON_ERROR(ready(), TAG, "not ready");
    s_intro = false;
    memset(s_buffers.mono, 0xFF, SNAP_MONO_BYTES);
    start_refresh(clear_panel);  /* takes about as long as preparing the photo */
    const esp_err_t prepared = prepare(photo, meta);
    ESP_RETURN_ON_ERROR(finish_refresh(), TAG, "clear to white");
    ESP_RETURN_ON_ERROR(prepared, TAG, "prepare");
    const esp_err_t developed = develop(photo);
    const esp_err_t ended = bsp_epd_sequence_end();
    ESP_RETURN_ON_ERROR(developed, TAG, "develop");
    return ended;
}

esp_err_t show_fix(const snap_notice_t *battery)
{
    show_wait();
    ESP_RETURN_ON_FALSE(s_ready, ESP_ERR_INVALID_STATE, TAG, "nothing developed");
    if (battery) snap_render_battery(*battery, s_buffers.gray4);
    return bsp_epd_update_gray4(s_buffers.gray4);
}

void show_intro(snap_caption_t status)
{
    show_wait();
    if (ready() != ESP_OK) return;
    const bool partial = s_intro && s_result == ESP_OK;
    if (partial) memcpy(s_buffers.previous, s_buffers.mono, SNAP_MONO_BYTES);
    snap_intro_frame(status, s_buffers.mono);
    s_intro = true;
    if (partial && !memcmp(s_buffers.previous, s_buffers.mono, SNAP_MONO_BYTES)) return;
    start_refresh(partial ? draw_caption : clear_panel);
}

void show_caption(snap_caption_t caption, snap_notice_t area)
{
    show_wait();
    if (area.version > 1 || ready() != ESP_OK) return;  /* logged there; captions are not essential */
    s_intro = false;
    snap_notice_frames(area, caption, s_buffers.mono, s_buffers.previous);
    start_refresh(draw_caption);
}

void show_wait(void)
{
    if (s_running) finish_refresh();
}

esp_err_t show_history(const snap_image_t *photo, const snap_metadata_t *meta, bool battery)
{
    show_wait();
    ESP_RETURN_ON_FALSE(snap_image_valid(photo), ESP_ERR_INVALID_ARG, TAG, "history");
    ESP_RETURN_ON_ERROR(ready(), TAG, "not ready");
    const buffers_t *b = &s_buffers;
    ESP_RETURN_ON_FALSE(snap_dither(photo, 4, b->tones, b->work), ESP_ERR_INVALID_ARG, TAG, "history tones");
    snap_render_gray4(photo, b->tones, b->gray4);
    snap_render_label(photo, meta, b->gray4);
    if (battery) snap_render_battery(snap_notice_area(photo, meta), b->gray4);
    s_intro = false;
    return bsp_epd_update_gray4(b->gray4);
}
