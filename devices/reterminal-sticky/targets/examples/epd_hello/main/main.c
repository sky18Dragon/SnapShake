/* SnapShake milestone 2: a shake or a key wakes the device and develops a
 * built-in test photo. Standby lasts 30 s, then the device sleeps deeply.
 *
 * Shake or top key: develop. Top key held 2 s: lock or unlock shaking.
 * Down key: next photo. */
#include <inttypes.h>
#include <time.h>

#include "bsp_button.h"
#include "bsp_buzzer.h"
#include "bsp_gauge.h"
#include "bsp_imu.h"
#include "bsp_power.h"
#include "codecraft_config.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "show.h"
#include "snap_motion.h"

static const char *TAG = "snapshake";

#define SAMPLE_MS        10
#define STANDBY_MS       30000
#define REST_TIMEOUT_MS  10000
#define KEY_SETTLE_MS    100   /* until the button task has a debounced level */
#define MOVING_RETRY_S   5     /* being carried: arm again soon */
#define PHOTO_COUNT      2
#define NVS_SPACE        "snapshake"
#define NVS_LOCK         "lock"
#define NVS_REPORT       "report"

extern const uint8_t portrait_start[] asm("_binary_test_portrait_pgm_start");
extern const uint8_t portrait_end[] asm("_binary_test_portrait_pgm_end");
extern const uint8_t landscape_start[] asm("_binary_test_landscape_pgm_start");
extern const uint8_t landscape_end[] asm("_binary_test_landscape_pgm_end");

typedef enum { EVENT_TIMEOUT, EVENT_SHAKE, EVENT_KEY, EVENT_KEY_LONG, EVENT_NEXT } event_t;

/* What happened since the last reset. Unplugging USB ends the serial log, so
 * every user wake-up also saves a report to flash for the next reset. */
typedef struct {
    int64_t elapsed_s;
    int32_t used_mah10;  /* 0.1 mAh; only meaningful on battery */
    uint32_t shakes;
    uint32_t false_wakes;
    uint32_t pauses;
} report_t;

static RTC_DATA_ATTR report_t s_report;
static RTC_DATA_ATTR time_t s_since;
static RTC_DATA_ATTR int s_start_mah10;
static RTC_DATA_ATTR snap_wake_guard_t s_guard;
static RTC_DATA_ATTR uint8_t s_photo;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static bool read_accel(snap_accel_t *a)
{
    return bsp_imu_read(&a->x, &a->y, &a->z) == ESP_OK;
}

static void beep(uint32_t hz, uint32_t ms)
{
    if (bsp_buzzer_tone(hz, ms) != ESP_OK) ESP_LOGW(TAG, "buzzer failed");
}

/* ---- Sleep ---- */

/* pause_s > 0 keeps shake wake-up off for that long. */
static _Noreturn void sleep_now(bool locked, uint32_t pause_s)
{
    bool on_motion = !locked && pause_s == 0;
    if (on_motion) {
        const esp_err_t armed = bsp_imu_arm_wake();
        on_motion = armed == ESP_OK;
        if (!on_motion) {
            pause_s = armed == ESP_ERR_TIMEOUT ? MOVING_RETRY_S : SNAP_WAKE_PAUSE_S;
            ESP_LOGW(TAG, "IMU not armed (%s), trying again in %" PRIu32 " s", esp_err_to_name(armed), pause_s);
        }
    }
    if (!on_motion) bsp_imu_stop();
    bsp_power_sleep(on_motion, pause_s);
}

/* The motion that woke us is already under way; watch whether it goes on. */
static bool confirm_shake(void)
{
    snap_shake_t shake = {0};
    const uint32_t start = now_ms();
    if (bsp_imu_start_sampling() != ESP_OK) return false;
    while (snap_shake_worth_watching(&shake, start, now_ms())) {
        snap_accel_t a;
        if (read_accel(&a) && snap_shake_update(&shake, a, now_ms())) {
            ESP_LOGI(TAG, "shake confirmed after %" PRIu32 " ms, largest swing %.1f g", now_ms() - start,
                     (double)shake.largest_g);
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
    }
    ESP_LOGI(TAG, "not a shake: %u swings, largest %.1f g", shake.swings, (double)shake.largest_g);
    return false;
}

/* Returns only for a real shake. Motion wake-up is off while locked, so the
 * device is unlocked here. */
static void require_shake(void)
{
    bool moved = false;
    if (bsp_imu_take_wake_event(&moved) == ESP_OK && moved && confirm_shake()) return;
    s_report.false_wakes++;
    const bool pause = moved && snap_wake_guard_false(&s_guard, (uint32_t)time(NULL));
    ESP_LOGI(TAG, "%s, back to sleep%s", moved ? "false wake-up" : "interrupt not from the IMU",
             pause ? ", shaking paused" : "");
    s_report.pauses += pause;
    sleep_now(false, pause ? SNAP_WAKE_PAUSE_S : 0);
}

/* ---- Saved state ---- */

static bool load(const char *key, void *data, size_t size)
{
    nvs_handle_t nvs;
    size_t stored = size;
    if (nvs_open(NVS_SPACE, NVS_READONLY, &nvs) != ESP_OK) return false;  /* never saved */
    const esp_err_t err = nvs_get_blob(nvs, key, data, &stored);
    nvs_close(nvs);
    return err == ESP_OK && stored == size;
}

static esp_err_t save(const char *key, const void *data, size_t size)
{
    nvs_handle_t nvs;
    ESP_RETURN_ON_ERROR(nvs_open(NVS_SPACE, NVS_READWRITE, &nvs), TAG, "nvs");
    esp_err_t err = nvs_set_blob(nvs, key, data, size);
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    return err;
}

static void log_report(const char *what, const report_t *r)
{
    ESP_LOGI(TAG, "%s: %" PRId64 " s, used %.1f mAh, %" PRIu32 " shakes, %" PRIu32 " false wake-ups, %" PRIu32 " pauses",
             what, r->elapsed_s, r->used_mah10 / 10.0, r->shakes, r->false_wakes, r->pauses);
}

/* After a reset show the saved report and start a new one, otherwise bring
 * the current one up to date and save it. */
static void update_report(bool reset)
{
    bsp_gauge_t gauge = {0};
    if (bsp_gauge_read(&gauge) == ESP_OK) {
        ESP_LOGI(TAG, "battery %d mV, %.1f mA, %.1f of %.1f mAh", gauge.voltage_mv, gauge.current_ma10 / 10.0,
                 gauge.remaining_mah10 / 10.0, gauge.design_mah10 / 10.0);
    }
    if (reset) {
        report_t saved;
        if (load(NVS_REPORT, &saved, sizeof(saved))) log_report("before this reset", &saved);
        s_since = time(NULL);
        s_start_mah10 = gauge.remaining_mah10;
        return;
    }
    s_report.elapsed_s = time(NULL) - s_since;
    s_report.used_mah10 = s_start_mah10 - gauge.remaining_mah10;
    log_report("since reset", &s_report);
    ESP_ERROR_CHECK_WITHOUT_ABORT(save(NVS_REPORT, &s_report, sizeof(s_report)));
}

static bool toggle_lock(bool locked)
{
    const bool wanted = !locked;
    if (save(NVS_LOCK, &wanted, sizeof(wanted)) != ESP_OK) {
        beep(400, 500);
        return locked;
    }
    locked = wanted;
    ESP_LOGI(TAG, "shaking %s", locked ? "locked" : "unlocked");
    beep(locked ? 2400 : 1600, 80);
    beep(locked ? 1600 : 2400, 80);
    return locked;
}

/* ---- Standby and print ---- */

static event_t wait_event(snap_press_t key, bool locked)
{
    snap_shake_t shake = {0};
    snap_press_t down = {0};
    const uint32_t start = now_ms();
    while (now_ms() - start < STANDBY_MS || key.down) {
        const uint32_t now = now_ms();
        const snap_press_event_t press = snap_press_update(&key, bsp_button_pressed(BSP_BUTTON_AI), now);
        if (press == SNAP_PRESS_SHORT) return EVENT_KEY;
        if (press == SNAP_PRESS_LONG) return EVENT_KEY_LONG;
        if (snap_press_update(&down, bsp_button_pressed(BSP_BUTTON_DOWN), now) == SNAP_PRESS_SHORT) return EVENT_NEXT;
        snap_accel_t a;
        if (!locked && read_accel(&a) && snap_shake_update(&shake, a, now)) {
            ESP_LOGI(TAG, "shake, largest swing %.1f g", (double)shake.largest_g);
            return EVENT_SHAKE;
        }
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
    }
    return EVENT_TIMEOUT;
}

static void wait_for_rest(void)
{
    snap_rest_t rest = {0};
    const uint32_t start = now_ms();
    bool still = false;
    while (!still && now_ms() - start < REST_TIMEOUT_MS) {
        snap_accel_t a;
        still = read_accel(&a) && snap_rest_update(&rest, a, now_ms());
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
    }
    ESP_LOGI(TAG, "%s after %" PRIu32 " ms", still ? "at rest" : "still moving", now_ms() - start);
}

static void print_photo(const snap_image_t *photo)
{
    esp_err_t err = show_develop(photo);
    if (err == ESP_OK) {
        wait_for_rest();
        err = show_fix();
    }
    ESP_LOGI(TAG, "print: %s", esp_err_to_name(err));
    beep(err == ESP_OK ? 2000 : 400, err == ESP_OK ? 60 : 500);
}

void app_main(void)
{
    ESP_ERROR_CHECK(bsp_power_hold());
    const bsp_wake_t wake = bsp_power_wake_source();
    static const char *const WAKE_NAMES[] = {"reset", "key", "motion", "timer"};
    ESP_LOGI(TAG, "started by %s", WAKE_NAMES[wake]);
    const esp_err_t imu = bsp_imu_init();
    if (imu != ESP_OK) ESP_LOGE(TAG, "shaking unavailable: %s", esp_err_to_name(imu));

    if (wake == BSP_WAKE_MOTION) require_shake();
    if (wake == BSP_WAKE_TIMER) sleep_now(false, 0);  /* the pause is over */

    s_guard = (snap_wake_guard_t){0};  /* the user is here, forget false wake-ups */
    if (wake == BSP_WAKE_MOTION) beep(2000, 60);
    ESP_ERROR_CHECK(codecraft_config_start());  /* also starts NVS */
    ESP_ERROR_CHECK(bsp_button_init(NULL, NULL));
    if (imu == ESP_OK) ESP_ERROR_CHECK_WITHOUT_ABORT(bsp_imu_start_sampling());
    if (wake == BSP_WAKE_MOTION) s_report.shakes++;
    update_report(wake == BSP_WAKE_RESET);

    snap_image_t photos[PHOTO_COUNT];
    const bool parsed = snap_pgm_parse(portrait_start, portrait_end - portrait_start, &photos[0]) &&
                        snap_pgm_parse(landscape_start, landscape_end - landscape_start, &photos[1]);
    ESP_ERROR_CHECK(parsed ? ESP_OK : ESP_ERR_INVALID_SIZE);

    bool locked = false;
    if (!load(NVS_LOCK, &locked, sizeof(locked))) locked = false;
    ESP_LOGI(TAG, "standby, shaking %s", locked ? "locked" : "unlocked");
    if (wake == BSP_WAKE_MOTION) print_photo(&photos[s_photo]);

    /* The press that woke the chip began before the button task did. */
    snap_press_t key = {.down = wake == BSP_WAKE_KEY};
    vTaskDelay(pdMS_TO_TICKS(KEY_SETTLE_MS));
    for (;;) {
        const event_t event = wait_event(key, locked);
        key = (snap_press_t){0};
        static const char *const EVENT_NAMES[] = {"timeout", "shake", "top key", "top key held", "down key"};
        ESP_LOGI(TAG, "event: %s", EVENT_NAMES[event]);
        s_report.shakes += event == EVENT_SHAKE;
        switch (event) {
        case EVENT_TIMEOUT:
            sleep_now(locked, 0);
        case EVENT_KEY_LONG:
            locked = toggle_lock(locked);
            key = (snap_press_t){.down = true, .reported = true};  /* ignore the release */
            break;
        case EVENT_NEXT:
            s_photo = (s_photo + 1) % PHOTO_COUNT;
            /* fall through */
        case EVENT_SHAKE:
        case EVENT_KEY:
            beep(2000, 60);
            print_photo(&photos[s_photo]);
            break;
        }
    }
}
