/* SnapShake: a shake or the top key fetches the newest photo from the camera
 * and develops it. After 30 s of standby the device sleeps deeply.
 *
 * Top key held 2 s: lock or unlock shaking. Down + top held 3 s: confirm replacement. */
#include <inttypes.h>
#include <stdatomic.h>
#include <string.h>
#include <time.h>

#include "album.h"

#include "bsp_button.h"
#include "bsp_buzzer.h"
#include "bsp_gauge.h"
#include "bsp_imu.h"
#include "bsp_power.h"
#include "bsp_sd.h"
#include "camera_link.h"
#include "codecraft_config.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "photo_decode.h"
#include "show.h"
#include "snap_motion.h"

static const char *TAG = "snapshake";

#define SAMPLE_MS        10
#define STANDBY_MS       30000
#define REST_TIMEOUT_MS  10000
#define KEY_SETTLE_MS    100   /* until the button task has a debounced level */
#define MOVING_RETRY_S   5     /* being carried: arm again soon */
#define FEEDBACK_MS      6000
#define BEEP_HZ          2000  /* 400 to 600 Hz cannot be heard on this buzzer */
#define BEEP_GAP_MS      120
#define REST_HINT_MS     1500
#define BATTERY_CHECK_S  (2 * 60 * 60)
#define WARN_BATTERY_MV  3650  /* provisional, not a charge percentage */
#define CLEAR_BATTERY_MV 3750  /* avoid toggling on small voltage rebounds */
#define LOW_BATTERY_MV   3500  /* first estimate, not measured under load */
#define NVS_SPACE        "snapshake"
#define NVS_LOCK         "lock"
#define NVS_REPORT       "report"
#define NVS_NOTICE       "notice"   /* safe refresh area on the current print */
#define NVS_PRINTED      "printed"  /* latest camera print, independent of browsing */
#define NVS_BATTERY      "battmark" /* only whether a charge prompt is on screen */
#define NVS_POWER_TRACE  "powertrace"
#define NVS_ALBUM        "album1"

typedef enum { EVENT_TIMEOUT, EVENT_SHAKE, EVENT_KEY, EVENT_LOCK, EVENT_PAIR, EVENT_PREV, EVENT_NEXT, EVENT_STATUS } event_t;

/* What happened since the last reset. Unplugging USB ends the serial log, so
 * every user wake-up also saves a report to flash for the next reset. */
typedef struct {
    int64_t elapsed_s;
    int32_t used_mah10;  /* 0.1 mAh; only meaningful on battery */
    uint32_t shakes;
    uint32_t false_wakes;
    uint32_t pauses;
} report_t;

typedef struct {
    album_pos_t position;
    uint32_t pending;  /* retry a missing preview when a card is inserted */
} history_t;

static history_t s_history;
static uint8_t *s_preview;
static event_t s_side;

static bool s_has_print, s_locked, s_replacing;
static bool s_marked, s_warn;
static snap_caption_t s_status;
static uint32_t s_clear_after, s_changed_at;
static atomic_bool s_cancel;
static RTC_DATA_ATTR time_t s_pause_until;
static snap_notice_t s_notice;
static RTC_DATA_ATTR report_t s_report;
static RTC_DATA_ATTR time_t s_since;
static RTC_DATA_ATTR int s_start_mah10;
static RTC_DATA_ATTR snap_wake_guard_t s_guard;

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
    else ESP_LOGI(TAG, "tone %" PRIu32 " Hz, %" PRIu32 " ms", hz, ms);
}

/* Results differ in rhythm, not in pitch. */
static void beep_times(int count, uint32_t ms)
{
    for (int i = 0; i < count; i++) {
        if (i > 0) vTaskDelay(pdMS_TO_TICKS(BEEP_GAP_MS));
        beep(BEEP_HZ, ms);
    }
}

static void beep_ok(void) { beep_times(1, 60); }
static void beep_done(void) { beep_times(2, 60); }
static void beep_no_new(void) { beep_times(1, 600); }
static void beep_low_battery(void) { beep_times(2, 600); }
static void beep_failed(void) { beep_times(3, 250); }
static void beep_cancel(void) { beep(1600, 250); }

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
    camera_link_stop();
    show_wait();
    /* A motion pause must still end on its own shorter deadline. */
    bsp_power_sleep(on_motion, pause_s ? pause_s : BATTERY_CHECK_S);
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
static void pause_feedback(void);

static void require_shake(void)
{
    bool moved = false;
    if (bsp_imu_take_wake_event(&moved) == ESP_OK && moved && confirm_shake()) return;
    s_report.false_wakes++;
    const bool pause = moved && snap_wake_guard_false(&s_guard, (uint32_t)time(NULL));
    ESP_LOGI(TAG, "%s, back to sleep%s", moved ? "false wake-up" : "interrupt not from the IMU",
             pause ? ", shaking paused" : "");
    s_report.pauses += pause;
    if (pause) pause_feedback();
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
    ESP_LOGI(TAG, "%s: %" PRId64 " s, used %.1f mAh, %" PRIu32 " shakes, %" PRIu32 " false wake-ups, %" PRIu32
             " pauses", what, r->elapsed_s, r->used_mah10 / 10.0, r->shakes, r->false_wakes, r->pauses);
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

/* Keep the photo and its label out of every transient refresh. Old prints
 * may have only the filename, with no versioned notice geometry. */
static void load_display(void)
{
    if (!load(NVS_BATTERY, &s_marked, sizeof(s_marked))) s_marked = false;
    s_warn = s_marked;
    char name[CAMERA_LINK_NAME_BYTES];
    bool known = load(NVS_PRINTED, name, sizeof(name)) && name[0];
    if (!load(NVS_ALBUM, &s_history, sizeof(s_history)))
        s_history = (history_t){.pending = known && name[0] != '!'};
    if (!load(NVS_NOTICE, &s_notice, sizeof(s_notice))) s_notice = (snap_notice_t){0};
    s_has_print = s_history.position.id || s_notice.version || known;
}

static void remember_marker(bool visible)
{
    if (visible == s_marked) return;
    s_marked = visible;
    ESP_ERROR_CHECK_WITHOUT_ABORT(save(NVS_BATTERY, &s_marked, sizeof(s_marked)));
    ESP_LOGI(TAG, "battery mark %s", visible ? "on" : "off");
}

static void feedback(snap_caption_t status, uint32_t timeout)
{
    /* Even an all-white mono frame outside the notice can fade a gray print.
     * Keep the panel idle, including on errors, lock changes and timeout. */
    if (s_has_print) return;
    s_status = status;
    s_clear_after = timeout;
    s_changed_at = now_ms();
    show_intro(status);
    remember_marker(status == SNAP_CAPTION_LOW_BATTERY);
}

static void restore(void)
{
    if (!s_has_print)
        feedback(!camera_link_paired() ? SNAP_CAPTION_NONE :
                 s_locked ? SNAP_CAPTION_LOCKED : SNAP_CAPTION_PAIRED, 0);
}

static void pause_feedback(void)
{
    ESP_ERROR_CHECK(codecraft_config_start());
    load_display();
    s_pause_until = time(NULL) + SNAP_WAKE_PAUSE_S;
    if (!s_marked) feedback(SNAP_CAPTION_PAUSED, 0);
}

static uint32_t pause_left(void)
{
    if (!s_pause_until) return 0;
    const time_t left = s_pause_until - time(NULL);
    return left > 0 && left <= SNAP_WAKE_PAUSE_S ? (uint32_t)left : 0;
}

static void shake_status(bool paired)
{
    if (!paired) { beep_failed(); return; }
    const bool paused = pause_left() != 0;
    ESP_LOGI(TAG, "shake status: %s", s_locked ? "locked" : paused ? "paused" : "ready");
    if (s_locked) {
        beep(2400, 80);
        beep(1600, 80);
    } else if (paused) {
        beep_times(3, 80);
    } else {
        beep(1600, 80);
        beep(2400, 80);
    }
}

static void toggle_lock(void)
{
    const bool wanted = !s_locked;
    if (save(NVS_LOCK, &wanted, sizeof(wanted)) != ESP_OK) {
        feedback(SNAP_CAPTION_SAVE_FAILED, FEEDBACK_MS);
        beep_failed();
        return;
    }
    s_locked = wanted;
    s_pause_until = 0;
    ESP_LOGI(TAG, "shaking %s", s_locked ? "locked" : "unlocked");
    feedback(s_locked ? SNAP_CAPTION_LOCKED : SNAP_CAPTION_UNLOCKED, FEEDBACK_MS);
    beep(s_locked ? 2400 : 1600, 80);
    beep(s_locked ? 1600 : 2400, 80);
}

static void button_edge(bsp_button_id_t id, bool pressed, void *arg)
{
    (void)arg;
    if (pressed && id == BSP_BUTTON_DOWN) atomic_store(&s_cancel, true);
}

static bool cancelled(void) { return atomic_load(&s_cancel); }

/* A blocking BLE call can outlast the hint deadline. Keep the worker
 * alive until notified, and finish its tone before any result sound. */
static atomic_bool s_hint_finished;

static void wait_hint(void *arg)
{
    (void)arg;
    if (!ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(8000))) {
        if (!cancelled()) beep(1800, 40);
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
    atomic_store(&s_hint_finished, true);
    vTaskDelete(NULL);
}

static event_t wait_event(snap_keys_t *keys, bool paired)
{
    snap_shake_t shake = {0};
    const uint32_t start = now_ms();
    snap_press_t status = {0};
    while (now_ms() - start < STANDBY_MS || keys->top.down || keys->combo.down || s_side) {
        const uint32_t now = now_ms();
        if (s_clear_after && now - s_changed_at >= s_clear_after) restore();
        if (!paired && cancelled() && (s_status == SNAP_CAPTION_PAIR_TIMEOUT ||
                                       s_status == SNAP_CAPTION_PAIR_MISSING ||
                                       s_status == SNAP_CAPTION_PAIR_REJECTED ||
                                       s_status == SNAP_CAPTION_SAVE_FAILED)) {
            restore();
            beep_cancel();
            keys->consumed = true;
            atomic_store(&s_cancel, false);
        }
        const bool top = bsp_button_pressed(BSP_BUTTON_AI);
        const bool down = bsp_button_pressed(BSP_BUTTON_DOWN);
        const bool up = bsp_button_pressed(BSP_BUTTON_UP);
        if (!keys->consumed && !top && !keys->top.down && !keys->combo.down && up && down) {
            s_side = EVENT_TIMEOUT;
            if (snap_press_update(&status, true, now, 600) == SNAP_PRESS_LONG) {
                keys->consumed = true;
                return EVENT_STATUS;
            }
            vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
            continue;
        }
        if (status.down) keys->consumed = true;
        status.down = false;
        /* Act on release. A held Down can still become Down + Top for
         * replacement. Swallow both releases after a chord or a busy key. */
        if (keys->consumed || top || keys->top.down || keys->combo.down || (up && down)) {
            s_side = EVENT_TIMEOUT;
            if (up && (top || down || keys->consumed)) keys->consumed = true;
        } else if (up || down) {
            s_side = up ? EVENT_PREV : EVENT_NEXT;
        } else if (s_side) {
            const event_t turn = s_side;
            s_side = EVENT_TIMEOUT;
            atomic_store(&s_cancel, false);
            return turn;
        }
        if (keys->consumed && up) {
            vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
            continue;
        }
        switch (snap_keys_update(keys, top, down, now)) {
        case SNAP_KEY_SWAP: return EVENT_PAIR;
        case SNAP_KEY_LOCK: return EVENT_LOCK;
        case SNAP_KEY_TOP: return EVENT_KEY;
        default: break;
        }
        snap_accel_t a;
        if (!s_locked && paired && !top && !down && !up && !keys->consumed && !pause_left() && read_accel(&a) &&
            snap_shake_update(&shake, a, now)) return EVENT_SHAKE;
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
    }
    return EVENT_TIMEOUT;
}

static void wait_for_rest(void)
{
    snap_rest_t rest = {0};
    const uint32_t start = now_ms();
    bool still = false, hinted = false;
    while (!still && now_ms() - start < REST_TIMEOUT_MS) {
        snap_accel_t a;
        still = read_accel(&a) && snap_rest_update(&rest, a, now_ms());
        if (!still && !hinted && now_ms() - start >= REST_HINT_MS) {
            /* The new print is still monochrome. Fixing replaces this hint. */
            show_caption(SNAP_CAPTION_REST, s_notice);
            hinted = true;
        }
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
    }
    ESP_LOGI(TAG, "%s after %" PRIu32 " ms", still ? "at rest" : "still moving", now_ms() - start);
}

static void progress(camera_progress_t stage)
{
    switch (stage) {
    case CAMERA_PROGRESS_CONFIRM:
        feedback(s_replacing ? SNAP_CAPTION_SWAP_CONFIRM : SNAP_CAPTION_PAIRING, 0);
        if (s_has_print) beep_ok();
        break;
    case CAMERA_PROGRESS_WAIT: feedback(SNAP_CAPTION_WAITING, 0); break;
    case CAMERA_PROGRESS_DOWNLOAD: feedback(SNAP_CAPTION_FETCHING, 0); break;
    }
}

static bool battery_low(void);

/* Require release after the chord, so its down key never cancels the
 * prompt. On a failed replacement only top retries, never a shake. */
static bool choose(bsp_button_id_t yes)
{
    const uint32_t start = now_ms();
    bool released = false;
    while (now_ms() - start < STANDBY_MS) {
        bool top = bsp_button_pressed(BSP_BUTTON_AI);
        bool up = bsp_button_pressed(BSP_BUTTON_UP);
        bool down = bsp_button_pressed(BSP_BUTTON_DOWN);
        if (!top && !down && !up) released = true;
        if (released && down) return false;
        if (released && (yes == BSP_BUTTON_UP ? up && !top : top && !up)) return true;
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
    }
    return false;
}

static void pair_camera(bool replace)
{
    s_replacing = replace;
    if (replace) {
        feedback(SNAP_CAPTION_SWAP, 0);
        ESP_LOGI(TAG, "replace: awaiting confirmation");
        if (s_has_print) beep_times(1, 250);
        if (!choose(BSP_BUTTON_UP)) goto cancel;
        ESP_LOGI(TAG, "replace: confirmed");
    }
    for (;;) {
        if (battery_low()) return;
        atomic_store(&s_cancel, false);
        if (bsp_button_pressed(BSP_BUTTON_DOWN)) goto cancel;
        feedback(replace ? SNAP_CAPTION_SWAP_SEARCH : SNAP_CAPTION_SEARCH, 0);
        const camera_link_result_t result = camera_link_pair(progress, cancelled);
        ESP_LOGI(TAG, "pairing: %s", camera_link_result_name(result));
        if (result == CAMERA_LINK_CANCELLED) goto cancel;
        if (result == CAMERA_LINK_OK) {
            /* A legacy print has no notice record. Keep a non-filename
             * marker so the next boot will not put the guide over it. */
            char unseen[CAMERA_LINK_NAME_BYTES] = {0};
            if (s_has_print && !s_notice.version) unseen[0] = '!';
            ESP_ERROR_CHECK_WITHOUT_ABORT(save(NVS_PRINTED, unseen, sizeof(unseen)));
            s_history.pending = 0;
            ESP_ERROR_CHECK_WITHOUT_ABORT(save(NVS_ALBUM, &s_history, sizeof(s_history)));
            feedback(replace ? SNAP_CAPTION_CHANGED : SNAP_CAPTION_PAIRED, replace ? FEEDBACK_MS : 0);
            beep_done();
            return;
        }
        beep_failed();
        if (!replace) {
            feedback(result == CAMERA_LINK_NOT_FOUND ? SNAP_CAPTION_PAIR_MISSING :
                     result == CAMERA_LINK_PAIR_TIMEOUT ? SNAP_CAPTION_PAIR_TIMEOUT :
                     result == CAMERA_LINK_SAVE_FAILED ? SNAP_CAPTION_SAVE_FAILED : SNAP_CAPTION_PAIR_REJECTED, 0);
            return;
        }
        feedback(SNAP_CAPTION_PAIR_FAILED, 0);
        ESP_LOGI(TAG, "replace: top to retry, down to cancel");
        if (!choose(BSP_BUTTON_AI)) break;
    }
cancel:
    if (replace) {
        feedback(SNAP_CAPTION_KEPT, FEEDBACK_MS);
    } else {
        restore();
    }
    ESP_LOGI(TAG, "pairing cancelled, selection unchanged");
    beep_cancel();
}

static esp_err_t develop_photo(const camera_link_photo_t *photo, const snap_image_t *image)
{
    const snap_notice_t area = snap_notice_area(image, &photo->metadata);
    const bool moving = area.right != s_notice.right || area.y != s_notice.y ||
                        area.wide != s_notice.wide || area.version != s_notice.version;
    if (moving) {
        /* If power fails mid-refresh, neither the previous nor the next
         * rectangle is known safe. Disable partial captions until reprinted. */
        const snap_notice_t pending = {.version = 2};
        ESP_RETURN_ON_ERROR(save(NVS_NOTICE, &pending, sizeof(pending)), TAG, "notice pending");
        s_notice = pending;
        s_has_print = true;
    }
    ESP_RETURN_ON_ERROR(show_develop(image, &photo->metadata, s_warn), TAG, "develop");
    s_notice = area;
    if (moving) ESP_ERROR_CHECK_WITHOUT_ABORT(save(NVS_NOTICE, &area, sizeof(area)));
    wait_for_rest();
    ESP_RETURN_ON_ERROR(show_fix(), TAG, "fix");
    remember_marker(s_warn);
    ESP_ERROR_CHECK_WITHOUT_ABORT(save(NVS_PRINTED, photo->name, sizeof(photo->name)));
    return ESP_OK;
}

static void report_failure(camera_link_result_t result)
{
    static const snap_caption_t TEXTS[] = {
        [CAMERA_LINK_NO_NEW] = SNAP_CAPTION_NO_NEW,         [CAMERA_LINK_NOT_PAIRED] = SNAP_CAPTION_NOT_PAIRED,
        [CAMERA_LINK_NOT_FOUND] = SNAP_CAPTION_NOT_FOUND,   [CAMERA_LINK_OFF] = SNAP_CAPTION_CAMERA_OFF,
        [CAMERA_LINK_FAILED] = SNAP_CAPTION_FAILED,
        [CAMERA_LINK_NO_JPEG] = SNAP_CAPTION_NO_JPEG,
        [CAMERA_LINK_BOND_REJECTED] = SNAP_CAPTION_INVALID,
    };
    const unsigned i = (unsigned)result;
    feedback(i < sizeof(TEXTS) / sizeof(*TEXTS) && TEXTS[i] ? TEXTS[i] : SNAP_CAPTION_FAILED, 0);
    if (result == CAMERA_LINK_NO_NEW) beep_no_new();
    else if (result == CAMERA_LINK_BOND_REJECTED || result == CAMERA_LINK_NOT_PAIRED) {
        // Three falling notes distinguish pairing recovery from a retry.
        beep(2400, 250);
        beep(2000, 250);
        beep(1600, 250);
    } else beep_failed();
}

static void cancel_fetch(void)
{
    ESP_LOGI(TAG, "fetch cancelled before display");
    restore();
    beep_cancel();
}

/* The camera buffer lives until the next fetch. Finish panel work first,
 * then use SPI2 exclusively for the card, before accepting a new event. */
static album_pos_t store_preview(const camera_link_photo_t *photo)
{
    album_pos_t pos = {0};
    const uint32_t start = now_ms();
    show_wait();
    if (bsp_sd_present() && bsp_sd_mount() == ESP_OK) {
        const bool saved = album_store(BSP_SD_ROOT, photo, &pos);
        const esp_err_t off = bsp_sd_unmount();
        if (!saved || off != ESP_OK) pos = (album_pos_t){0};
    }
    ESP_LOGI(TAG, "preview: %s in %" PRIu32 " ms", pos.id ? "saved" : "failed", now_ms() - start);
    return pos;
}

static void storage_warning(void)
{
    ESP_LOGW(TAG, "TF unavailable or archive incomplete");
    beep(1600, 450);
}

static void browse(bool newer)
{
    show_wait();
    if (!s_preview) s_preview = heap_caps_malloc(CAMERA_PREVIEW_MAX, MALLOC_CAP_SPIRAM);
    if (!s_preview || bsp_sd_mount() != ESP_OK) {
        storage_warning();
        return;
    }
    camera_link_photo_t photo;
    album_pos_t selected;
    album_result_t result = album_step(BSP_SD_ROOT, s_history.position, newer, s_preview, &photo, &selected);
    if (bsp_sd_unmount() != ESP_OK) result = ALBUM_ERROR;
    if (result == ALBUM_END) {
        beep(1600, 100);
        return;
    }
    snap_image_t image;
    if (result != ALBUM_OK || photo_decode(photo.jpeg, photo.length, &photo.metadata, &image) != ESP_OK ||
        show_history(&image, &photo.metadata, s_warn) != ESP_OK) {
        storage_warning();
        return;
    }
    s_has_print = true;
    s_clear_after = 0;
    s_status = SNAP_CAPTION_NONE;
    remember_marker(s_warn);
    s_history.position = selected;
    if (save(NVS_ALBUM, &s_history, sizeof(s_history)) != ESP_OK) storage_warning();
    ESP_LOGI(TAG, "history: page displayed");
}

/* The panel keeps the old photo until the new one is decoded. */
static void print_newest(void)
{
    camera_link_photo_t photo;
    char printed[CAMERA_LINK_NAME_BYTES] = "";
    if (!load(NVS_PRINTED, printed, sizeof(printed))) printed[0] = '\0';
    ESP_LOGI(TAG, "fetch: %s", s_has_print ? "protect print" : "first print");
    TaskHandle_t hint = NULL;
    atomic_store(&s_hint_finished, false);
    if (xTaskCreate(wait_hint, "fetch_hint", 3072, NULL, 3, &hint) != pdPASS) {
        ESP_LOGW(TAG, "wait hint unavailable");
        hint = NULL;
    }
    feedback(SNAP_CAPTION_CONNECTING, 0);
    const bool retry = s_history.pending && printed[0] && bsp_sd_present();
    const camera_link_result_t fetched = camera_link_fetch(printed, &photo, progress, cancelled, retry);
    snap_image_t image;
    const esp_err_t decoded = fetched == CAMERA_LINK_OK && !cancelled()
        ? photo_decode(photo.jpeg, photo.length, &photo.metadata, &image) : ESP_FAIL;
    if (hint) {
        xTaskNotifyGive(hint);
        while (!atomic_load(&s_hint_finished)) vTaskDelay(1);
    }
    if (fetched == CAMERA_LINK_HOTSPOT_UNCONFIRMED) {
        report_failure(fetched);
        return;
    }
    if (fetched == CAMERA_LINK_CANCELLED || cancelled()) {
        cancel_fetch();
        return;
    }
    if (fetched != CAMERA_LINK_OK) {
        ESP_LOGI(TAG, "fetch result: %s", camera_link_result_name(fetched));
        report_failure(fetched);
        return;
    }
    if (retry && !strncmp(printed, photo.name, sizeof(printed))) {
        /* Backfill without changing the displayed page or its cursor. */
        if (decoded != ESP_OK) { storage_warning(); return; }
    } else {
        const esp_err_t err = decoded == ESP_OK ? develop_photo(&photo, &image) : decoded;
        ESP_LOGI(TAG, "print: %s", esp_err_to_name(err));
        if (err != ESP_OK) {
            report_failure(CAMERA_LINK_FAILED);
            return;
        }
        s_status = SNAP_CAPTION_NONE;
        s_clear_after = 0;
        s_history = (history_t){.pending = 1};
        ESP_ERROR_CHECK_WITHOUT_ABORT(save(NVS_ALBUM, &s_history, sizeof(s_history)));
    }
    const album_pos_t pos = store_preview(&photo);
    if (!pos.id) { storage_warning(); return; }
    history_t committed = s_history;
    if (!committed.position.id) committed.position = pos;
    committed.pending = 0;
    if (save(NVS_ALBUM, &committed, sizeof(committed)) != ESP_OK) {
        storage_warning();
        return;
    }
    s_history = committed;
    beep_done();
}

/* USB removal ends serial capture. Retain the most recent discharge
 * episode, writing only on transitions, never on every gauge sample. */
typedef struct {
    int mv, ma10;
} power_point_t;

typedef struct {
    power_point_t warning, cutoff, recovery;
} power_trace_t;

static power_trace_t s_trace;

static void trace_power(const bsp_gauge_t *gauge, bool blocked)
{
    const power_point_t point = {gauge->voltage_mv, gauge->current_ma10};
    bool changed = false;
    if (s_warn && (!s_trace.warning.mv || s_trace.recovery.mv)) {
        s_trace = (power_trace_t){.warning = point};
        changed = true;
    }
    if (blocked && !s_trace.cutoff.mv) {
        s_trace.cutoff = point;
        changed = true;
    }
    if (!s_warn && s_trace.warning.mv && !s_trace.recovery.mv &&
        (point.ma10 > 0 || point.mv >= CLEAR_BATTERY_MV)) {
        s_trace.recovery = point;
        changed = true;
    }
    if (changed) ESP_ERROR_CHECK_WITHOUT_ABORT(save(NVS_POWER_TRACE, &s_trace, sizeof(s_trace)));
}

static void load_power_trace(void)
{
    if (!load(NVS_POWER_TRACE, &s_trace, sizeof(s_trace))) s_trace = (power_trace_t){0};
    if (!s_trace.warning.mv) return;
    if (!s_trace.recovery.mv) s_warn = true;
    ESP_LOGI(TAG, "last battery episode (mV, 0.1mA; 0 mV = missing): warn %d/%d, cutoff %d/%d, recovery %d/%d",
             s_trace.warning.mv, s_trace.warning.ma10, s_trace.cutoff.mv, s_trace.cutoff.ma10,
             s_trace.recovery.mv, s_trace.recovery.ma10);
}

/* Keep the original radio cutoff separate from the earlier visual warning.
 * A failed read must not make a charge mark disappear. */
static bool sample_battery(void)
{
    bsp_gauge_t gauge;
    if (bsp_gauge_read(&gauge) != ESP_OK || gauge.voltage_mv <= 0) return false;
    const bool discharging = gauge.current_ma10 <= 0;
    s_warn = discharging && gauge.voltage_mv < (s_warn ? CLEAR_BATTERY_MV : WARN_BATTERY_MV);
    const bool blocked = discharging && gauge.voltage_mv < LOW_BATTERY_MV;
    trace_power(&gauge, blocked);
    ESP_LOGI(TAG, "battery sample %d mV, %.1f mA, warn=%d blocked=%d", gauge.voltage_mv,
             gauge.current_ma10 / 10.0, s_warn, blocked);
    return blocked;
}

/* Runs on a state change only. A stored cursor must still identify this
 * exact print. Never substitute another page or overlay a mono refresh. */
static void sync_battery_mark(void)
{
    if (s_marked == s_warn) return;
    if (!s_has_print) {
        if (s_warn) feedback(SNAP_CAPTION_LOW_BATTERY, 0);
        else restore();
        return;
    }
    if (!s_history.position.id || !bsp_sd_present()) return;
    show_wait();
    if (!s_preview) s_preview = heap_caps_malloc(CAMERA_PREVIEW_MAX, MALLOC_CAP_SPIRAM);
    if (!s_preview || bsp_sd_mount() != ESP_OK) return;
    camera_link_photo_t photo;
    const bool current = album_current(BSP_SD_ROOT, s_history.position, s_preview, &photo);
    if (bsp_sd_unmount() != ESP_OK || !current) return;
    snap_image_t image;
    if (photo_decode(photo.jpeg, photo.length, &photo.metadata, &image) == ESP_OK &&
        show_history(&image, &photo.metadata, s_warn) == ESP_OK) remember_marker(s_warn);
}

static bool battery_low(void)
{
    if (!sample_battery()) return false;
    ESP_LOGW(TAG, "battery low: operation blocked");
    beep_low_battery();
    sync_battery_mark();
    return true;
}

void app_main(void)
{
    ESP_ERROR_CHECK(bsp_power_hold());
    const bsp_wake_t wake = bsp_power_wake_source();
    static const char *const WAKE_NAMES[] = {"reset", "key", "motion", "timer", "up", "down"};
    ESP_LOGI(TAG, "started by %s", WAKE_NAMES[wake]);
    const esp_err_t imu = bsp_imu_init();
    if (imu != ESP_OK) ESP_LOGE(TAG, "shaking unavailable: %s", esp_err_to_name(imu));

    if (wake == BSP_WAKE_MOTION) require_shake();
    if (wake == BSP_WAKE_TIMER) {
        /* No pairing, fetch, sound or 30 s standby on a maintenance wake. */
        ESP_ERROR_CHECK(codecraft_config_start());
        load_display();
        load_power_trace();
        if (!load(NVS_LOCK, &s_locked, sizeof(s_locked))) s_locked = false;
        sample_battery();
        if (s_pause_until && !s_warn) restore();
        s_pause_until = 0;
        sync_battery_mark();
        sleep_now(s_locked || !camera_link_paired(), 0);
    }

    s_guard = (snap_wake_guard_t){0};

    ESP_ERROR_CHECK(codecraft_config_start());
    load_display();
    load_power_trace();
    ESP_ERROR_CHECK(bsp_button_init(button_edge, NULL));
    if (imu == ESP_OK) ESP_ERROR_CHECK_WITHOUT_ABORT(bsp_imu_start_sampling());
    if (wake == BSP_WAKE_MOTION) s_report.shakes++;
    update_report(wake == BSP_WAKE_RESET);
    if (!load(NVS_LOCK, &s_locked, sizeof(s_locked))) s_locked = false;

    bool paired = camera_link_paired();  /* reads NVS only, no radio */
    if (wake == BSP_WAKE_RESET) {
        s_pause_until = 0;
        sample_battery();
        if (!s_has_print && !s_warn) restore();
        sync_battery_mark();
    }
    s_side = wake == BSP_WAKE_UP_KEY ? EVENT_PREV : wake == BSP_WAKE_DOWN_KEY ? EVENT_NEXT : EVENT_TIMEOUT;
    snap_keys_t keys = {.top = {.down = wake == BSP_WAKE_KEY}};
    if (wake == BSP_WAKE_MOTION && paired && !s_locked && !battery_low()) {
        beep_ok();
        print_newest();
        keys.consumed = bsp_button_pressed(BSP_BUTTON_AI) || bsp_button_pressed(BSP_BUTTON_DOWN) ||
                        bsp_button_pressed(BSP_BUTTON_UP);
    }

    vTaskDelay(pdMS_TO_TICKS(KEY_SETTLE_MS));
    /* Include startup time when both buttons are already down at wake. */
    if ((wake == BSP_WAKE_KEY || wake == BSP_WAKE_DOWN_KEY) &&
        bsp_button_pressed(BSP_BUTTON_AI) && bsp_button_pressed(BSP_BUTTON_DOWN))
        keys.combo.down = true;
    for (;;) {
        const event_t event = wait_event(&keys, paired);
        static const char *const EVENT_NAMES[] = {"timeout", "shake", "top key", "lock", "pair", "previous", "next", "shake status"};
        ESP_LOGI(TAG, "event: %s", EVENT_NAMES[event]);
        s_report.shakes += event == EVENT_SHAKE;
        switch (event) {
        case EVENT_TIMEOUT:
            sample_battery();
            sync_battery_mark();
            const uint32_t remaining = pause_left();
            if (s_pause_until && !remaining) {
                s_pause_until = 0;
                if (!s_warn) restore();
            }
            sleep_now(s_locked || !paired, remaining);
        case EVENT_STATUS:
            shake_status(paired);
            break;
        case EVENT_PREV:
        case EVENT_NEXT:
            if (!battery_low()) browse(event == EVENT_NEXT);
            break;
        case EVENT_LOCK:
            if (paired) toggle_lock();
            else restore();
            break;
        case EVENT_PAIR:
            if (paired) {
                pair_camera(true);
                paired = camera_link_paired();
            } else restore();
            keys = (snap_keys_t){.consumed = true};
            break;
        case EVENT_KEY:
        case EVENT_SHAKE:
            if (event == EVENT_KEY) s_pause_until = 0;
            if (!paired) {
                pair_camera(false);
                paired = camera_link_paired();
            } else if (!battery_low()) {
                atomic_store(&s_cancel, false);
                beep_ok();
                print_newest();
            }
            break;
        }
        // A key held during a blocking operation is not a new press.
        if (bsp_button_pressed(BSP_BUTTON_AI) || bsp_button_pressed(BSP_BUTTON_DOWN) ||
            bsp_button_pressed(BSP_BUTTON_UP)) keys = (snap_keys_t){.consumed = true};
    }
}
