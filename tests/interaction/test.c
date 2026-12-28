#include <stdlib.h>
#include <string.h>
#include "album.h"
#include "bsp_sd.h"
#include "bsp_power.h"
#include "bsp_button.h"
#include "bsp_buzzer.h"
#include "bsp_gauge.h"
#include "bsp_imu.h"
#include "camera_link.h"
#include "photo_decode.h"
#include "show.h"
#include "snap_motion.h"

extern void app_main(void);
static const char *scenario;
#define IS(name) (strcmp(scenario, name) == 0)
static uint32_t ms;
static bool pause_wake;
static bool paired, print, swap, timer_wake;
static bool decoded, developing;
static uint32_t tones[16], notes[16];
static int pages, reads, stores, mounts, unmounts, positions;
static bool viewing, marked;
static int mark_writes, reloads, traces;
enum { CHECK_S = 7200 };
static int fetches, pairs, fixes, notices, saved, beeps, locked;
static bsp_button_cb_t edge;
static snap_caption_t last;
static bool seen[SNAP_CAPTION_COUNT];

void vTaskDelay(uint32_t t) { ms += t; assert(ms < 120000); }
// Replay the worker at join with the elapsed virtual time of the blocking call.
static uint32_t hint_start;
static bool hint_running;
int xTaskCreate(TaskHandle_t fn, const char *name, int stack, void *arg, int priority, TaskHandle_t *task)
{
    (void)name; (void)stack; (void)arg; (void)priority;
    assert(!hint_running);
    hint_running = true;
    hint_start = ms;
    *task = fn;
    return pdPASS;
}
uint32_t ulTaskNotifyTake(int clear, uint32_t timeout)
{
    assert(clear && (timeout == 8000 || timeout == portMAX_DELAY));
    return ms - hint_start < timeout;
}
void xTaskNotifyGive(TaskHandle_t fn) { assert(hint_running); fn(NULL); }
void vTaskDelete(void *task) { assert(!task); hint_running = false; }

int64_t esp_timer_get_time(void) { return (int64_t)ms * 1000; }
esp_err_t codecraft_config_start(void) { return ESP_OK; }
esp_err_t nvs_open(const char *key, int mode, nvs_handle_t *n)
{ (void)key; (void)mode; *n = 1; return ESP_OK; }
esp_err_t nvs_commit(nvs_handle_t n) { (void)n; return ESP_OK; }
void nvs_close(nvs_handle_t n) { (void)n; }
esp_err_t nvs_get_blob(nvs_handle_t n, const char *key, void *out, size_t *size)
{
    (void)n;
    if (!strcmp(key, "battmark")) {
        assert(*size == sizeof(marked));
        memcpy(out, &marked, *size);
        return ESP_OK;
    }
    if (print && !IS("upgrade") && !strcmp(key, "album1")) {
        assert(*size == 12);
        uint32_t state[3] = {3, 77, IS("retry_save")};
        memcpy(out, state, sizeof(state));
        return ESP_OK;
    }
    if ((IS("status_locked") || IS("locked_key") || IS("timer_locked")) && !strcmp(key, "lock")) {
        *(bool *)out = true;
        locked = 1;
        return ESP_OK;
    }
    if (print && !IS("swap_legacy") && !IS("legacy") && !strcmp(key, "notice")) {
        assert(*size == sizeof(snap_notice_t));
        *(snap_notice_t *)out = (snap_notice_t){440, 618, 0, 1};
        return ESP_OK;
    }
    if (print && !strcmp(key, "printed")) {
        assert(*size == CAMERA_LINK_NAME_BYTES);
        strcpy(out, fixes ? "new" : "old");
        return ESP_OK;
    }
    return ESP_FAIL;
}
esp_err_t nvs_set_blob(nvs_handle_t n, const char *key, const void *in, size_t size)
{
    (void)n; (void)size;
    if (!strcmp(key, "battmark")) {
        assert(size == sizeof(marked) && marked != *(const bool *)in);
        marked = *(const bool *)in;
        mark_writes++;
    }
    if (!strcmp(key, "powertrace")) {
        int data[6];
        assert(size == sizeof(data));
        memcpy(data, in, size);
        traces++;
        if (IS("low_missing")) assert(data[0] == 3499 && data[2] == 3499 && !data[4]);
        if (IS("warn_print")) assert(data[0] == 3500 && !data[2]);
        if (IS("recharge") && traces == 2) assert(data[2] == 3300 && data[4] == 4000);
    }
    if (!strcmp(key, "album1")) {
        if (fixes) {
            uint32_t state[3];
            assert(size == sizeof(state));
            memcpy(state, in, size);
            if (!positions) assert(!state[0] && state[2] == 1);
            else assert(unmounts == 1 + reloads && state[0] == 4 && !state[2]);
        }
        positions++;
    }
    if (!strcmp(key, "printed")) {
        saved++;
        assert(!strcmp(in, IS("swap_legacy") ? "!" : swap || IS("pair") ? "" : "new"));
    }
    if (!strcmp(key, "lock")) locked++;
    return ESP_OK;
}
esp_err_t bsp_power_hold(void) { return ESP_OK; }
bsp_wake_t bsp_power_wake_source(void)
{
    if (IS("status_pause") || IS("pause_top"))
        return !pause_wake ? BSP_WAKE_MOTION : IS("pause_top") ? BSP_WAKE_KEY : BSP_WAKE_UP_KEY;
    if (IS("status_ready") || IS("status_locked") || IS("short_status")) return BSP_WAKE_DOWN_KEY;
    if (!strncmp(scenario, "timer_", 6)) return BSP_WAKE_TIMER;
    if (IS("previous") || IS("page_bad") || IS("page_end") || IS("history_top") ||
        IS("history_offline") || IS("page_pair") || IS("page_held")) return BSP_WAKE_UP_KEY;
    if (IS("next") || IS("down_chord")) return BSP_WAKE_DOWN_KEY;
    return timer_wake ? BSP_WAKE_TIMER : IS("guide") ? BSP_WAKE_RESET : (IS("guard") || IS("motion")) ? BSP_WAKE_MOTION : BSP_WAKE_KEY; }
esp_err_t bsp_imu_init(void) { return ESP_OK; }
esp_err_t bsp_imu_take_wake_event(bool *m) { *m = true; return ESP_OK; }
esp_err_t bsp_imu_start_sampling(void) { return ESP_OK; }
esp_err_t bsp_imu_stop(void) { return ESP_OK; }
esp_err_t bsp_imu_arm_wake(void) { return ESP_OK; }
esp_err_t bsp_imu_read(float *x, float *y, float *z)
{
    const int phase = (int)(ms % 200);
    *x = IS("motion") && ms < 700 ? (abs(phase - 100) - 50) * 0.03f : 0;
    *y = 0;
    *z = IS("download") ? (ms / 50) % 2 : 1;
    return ESP_OK;
}
esp_err_t bsp_gauge_read(bsp_gauge_t *g)
{
    if (IS("timer_error")) return ESP_FAIL;
    int mv = 4000;
    if (IS("low") || IS("low_missing") || IS("low_corrupt") || IS("first_low") ||
        IS("charging") || (IS("recharge") && ms < 2500)) mv = 3300;
    if (IS("warn_print") || IS("previous") || IS("timer_warn") || IS("timer_locked") ||
        IS("timer_same") || IS("timer_charge")) mv = 3600;
    if (IS("timer_hold")) mv = 3700;
    if (IS("timer_clear")) mv = 3750;
    if (IS("timer_normal")) mv = 3650;
    if (IS("low_missing")) mv = 3499;
    if (IS("warn_print")) mv = 3500;
    if (IS("timer_warn")) mv = 3649;
    *g = (bsp_gauge_t){.voltage_mv = mv, .current_ma10 = IS("charging") || IS("timer_charge") ? 100 : 0};
    return ESP_OK;
}
esp_err_t bsp_buzzer_tone(uint32_t hz, uint32_t t)
{ assert(beeps < 16); notes[beeps] = hz; tones[beeps++] = t; vTaskDelay(t); return ESP_OK; }
esp_err_t bsp_button_init(bsp_button_cb_t cb, void *arg)
{ (void)arg; edge = cb; return ESP_OK; }
bool bsp_button_pressed(bsp_button_id_t id)
{
    if ((IS("status_ready") || IS("status_locked") || IS("status_pause") || IS("short_status"))
        && ms < (IS("short_status") ? 400u : 1100u)) return id != BSP_BUTTON_AI;
    if (IS("busy_down") && fetches && ms < 2000) return id == BSP_BUTTON_DOWN;
    if (IS("page_pair") && ms >= 800 && ms < 940) return id == BSP_BUTTON_DOWN;
    if (IS("page_held") && ms < 2000) return id == BSP_BUTTON_UP;
    if (IS("history_top") && ms >= 900 && ms < 1010) return id == BSP_BUTTON_AI;
    if (IS("down_chord") && ms < 3400) return id == BSP_BUTTON_DOWN || (id == BSP_BUTTON_AI && ms > 250);
    if (IS("down_chord") && ms >= 3600 && ms < 3800) return id == BSP_BUTTON_DOWN;
    if (swap) {
        if (ms < 3300) return id != BSP_BUTTON_UP;
        if (ms >= 3500 && ms < 3660 && !IS("expire"))
            return id == (IS("abort") ? BSP_BUTTON_DOWN : BSP_BUTTON_UP);
        if (IS("swap_retry") && ms >= 6000 && ms < 6170) return id == BSP_BUTTON_AI;
    }
    if (IS("combo_abort") && ms < 1500) return id != BSP_BUTTON_UP;
    if (IS("busy_key") && fetches && ms < 3000) return id == BSP_BUTTON_AI;
    if (IS("shake_lock") && ms < 2100) return id == BSP_BUTTON_AI;
    if ((IS("retry") || IS("first_repeat") || IS("cancel_retry") || IS("recharge")) && ms >= 3000 && ms < 3200) return id == BSP_BUTTON_AI;
    return false;
}
bool camera_link_paired(void) { return paired; }
void camera_link_stop(void) {}
const char *camera_link_result_name(camera_link_result_t r) { (void)r; return ""; }
camera_link_result_t camera_link_pair(camera_progress_fn progress, camera_cancel_fn cancelled)
{
    pairs++;
    if (print) assert(swap && !notices && tones[0] == 250);
    else assert(last == (swap ? SNAP_CAPTION_SWAP_SEARCH : SNAP_CAPTION_SEARCH));
    progress(CAMERA_PROGRESS_CONFIRM);
    if (IS("cancel") || IS("swap_cancel")) {
        edge(BSP_BUTTON_DOWN, true, NULL);
        edge(BSP_BUTTON_DOWN, false, NULL);
        assert(cancelled());
        return CAMERA_LINK_CANCELLED;
    }
    assert(!cancelled());
    if (IS("pair_missing")) return CAMERA_LINK_NOT_FOUND;
    if (IS("pair_reject")) return CAMERA_LINK_FAILED;
    if (IS("pair_save")) return CAMERA_LINK_SAVE_FAILED;
    if (IS("timeout") || (IS("swap_retry") && pairs == 1)) return CAMERA_LINK_PAIR_TIMEOUT;
    paired = true;
    return CAMERA_LINK_OK;
}
camera_link_result_t camera_link_fetch(const char *known, camera_link_photo_t *p, camera_progress_fn progress, camera_cancel_fn cancelled, bool retry_known)
{
    assert(retry_known == (IS("retry_save") || IS("upgrade")));
    assert(paired && !strcmp(known, !print ? "" : fixes ? "new" : "old"));
    if (!print) assert(last == SNAP_CAPTION_CONNECTING);
    assert(!cancelled());
    fetches++;
    if (IS("slow") || IS("early") || IS("slow_cancel") || IS("off_unconfirmed")) {
        if (IS("slow_cancel") || IS("off_unconfirmed")) edge(BSP_BUTTON_DOWN, true, NULL);
        vTaskDelay(IS("early") ? 7999 : IS("slow_cancel") ? 8000 : 18000);
        return IS("off_unconfirmed") ? CAMERA_LINK_HOTSPOT_UNCONFIRMED : CAMERA_LINK_NO_NEW;
    }
    if (IS("pause_top")) return CAMERA_LINK_NO_NEW;
    if (IS("history_top")) return CAMERA_LINK_NO_NEW;
    if (IS("busy_down")) { edge(BSP_BUTTON_DOWN, true, NULL); return CAMERA_LINK_CANCELLED; }
    if (IS("first_off")) return CAMERA_LINK_OFF;
    if (IS("first_missing")) return CAMERA_LINK_NOT_FOUND;
    if (IS("first_invalid")) return CAMERA_LINK_BOND_REJECTED;
    if (IS("offline")) return CAMERA_LINK_OFF;
    if (IS("invalid")) return CAMERA_LINK_BOND_REJECTED;
    progress(CAMERA_PROGRESS_WAIT);
    if (IS("cancel_wait") || IS("first_cancel") || (IS("cancel_retry") && fetches == 1)) {
        edge(BSP_BUTTON_DOWN, true, NULL);
        edge(BSP_BUTTON_DOWN, false, NULL);
        assert(cancelled());
        return CAMERA_LINK_CANCELLED;
    }
    if (IS("locked_key") || IS("busy_key") || IS("duplicate") || IS("motion") || IS("legacy") || fixes) return CAMERA_LINK_NO_NEW;
    if (IS("jpeg") || IS("first_error")) return CAMERA_LINK_NO_JPEG;
    progress(CAMERA_PROGRESS_DOWNLOAD);
    if (IS("interrupted") || (IS("retry") && fetches == 1)) return CAMERA_LINK_FAILED;
    if (IS("cancel_late")) edge(BSP_BUTTON_DOWN, true, NULL);
    *p = (camera_link_photo_t){.name = "new"};
    if (retry_known) strcpy(p->name, "old");
    return CAMERA_LINK_OK;
}
bool bsp_sd_present(void) { return !IS("no_card") && !IS("low_missing"); }
esp_err_t bsp_sd_mount(void) { assert(mounts == unmounts); mounts++; return ESP_OK; }
esp_err_t bsp_sd_unmount(void) { unmounts++; return ESP_OK; }
bool album_store(const char *root, const camera_link_photo_t *p, album_pos_t *out)
{
    (void)root; (void)p;
    assert(decoded && !developing && mounts > unmounts);
    if (!IS("upgrade") && !IS("retry_save")) {
        assert(fixes == 1 && saved == 1 && positions == 1);
        assert(tones[beeps-1] == 60 && (beeps == 1 || tones[beeps-2] != 60));
    }
    stores++;
    *out = (album_pos_t){4, 100};
    return !IS("write_fail");
}
bool album_current(const char *root, album_pos_t from, uint8_t *buf, camera_link_photo_t *p)
{
    (void)root;
    assert(mounts > unmounts && from.id == 3 && from.tag == 77);
    reloads++;
    if (IS("low_corrupt")) return false;
    *p = (camera_link_photo_t){.jpeg = buf, .length = 1};
    viewing = true;
    return true;
}
album_result_t album_step(const char *root, album_pos_t from, bool newer, uint8_t *buf,
                          camera_link_photo_t *p, album_pos_t *out)
{
    (void)root;
    assert(mounts > unmounts && from.id == (reads ? 2u : 3u));
    assert(newer == (IS("next") || reads != 0));
    reads++;
    if (IS("page_end")) return ALBUM_END;
    if (IS("page_bad")) return ALBUM_ERROR;
    *out = (album_pos_t){newer ? from.id+1 : from.id-1, 99};
    *p = (camera_link_photo_t){.jpeg = buf, .length = 1};
    viewing = true;
    return ALBUM_OK;
}
esp_err_t show_history(const snap_image_t *image, const snap_metadata_t *meta, bool battery)
{
    (void)image; (void)meta;
    assert(viewing && decoded && !developing && mounts == unmounts);
    assert(battery == (IS("timer_warn") || IS("timer_locked") || IS("previous") || IS("low") || IS("recharge")));
    pages++;
    return ESP_OK;
}
esp_err_t photo_decode(const uint8_t *j, size_t len, const snap_metadata_t *m, snap_image_t *i)
{ (void)j; (void)len; (void)m; *i = (snap_image_t){.luma = (const uint8_t *)"test"};
    if (IS("decode_error")) return ESP_FAIL;
    if (IS("cancel_decode")) edge(BSP_BUTTON_DOWN, true, NULL);
    decoded = true;
    return ESP_OK; }
snap_notice_t snap_notice_area(const snap_image_t *i, const snap_metadata_t *m)
{ (void)i; (void)m; return (snap_notice_t){440, 618, 0, 1}; }
esp_err_t show_develop(const snap_image_t *i, const snap_metadata_t *m, bool battery)
{
    (void)i; (void)m;
    assert(battery == IS("warn_print"));
    assert(decoded && !developing && mounts == reloads && !stores);
    developing = true;
    return ESP_OK;
}
esp_err_t show_fix(void)
{
    assert(developing && mounts == reloads && !stores);
    developing = false;
    print = true;
    fixes++;
    last = SNAP_CAPTION_NONE;
    return ESP_OK;
}
void show_wait(void) {}
void show_intro(snap_caption_t s) { assert(!print && !developing); seen[last = s] = true; notices++; }
void show_caption(snap_caption_t s, snap_notice_t area)
{ assert(developing && s == SNAP_CAPTION_REST && area.right == 440 && area.y == 618); seen[last = s] = true; notices++; }

_Noreturn void bsp_power_sleep(bool motion, uint32_t timer)
{
    assert(mounts == unmounts);
    if (!strncmp(scenario, "timer_", 6)) {
        const bool add = IS("timer_warn") || IS("timer_locked");
        const bool remove = IS("timer_clear") || IS("timer_charge");
        assert(timer == CHECK_S && motion == !IS("timer_locked"));
        assert(!fetches && !pairs && !beeps && !notices && !reads && !positions && !stores);
        assert(pages == (add || remove) && pages == mark_writes && pages == reloads && mounts == pages);
        assert(marked == (add || IS("timer_hold") || IS("timer_same") || IS("timer_error")));
        printf("interaction %-14s PASSED\n", scenario);
        exit(0);
    }
    assert(!hint_running);
    if (IS("slow") || IS("early") || IS("slow_cancel") || IS("off_unconfirmed")) {
        assert(fetches == 1 && !fixes && !stores && !notices);
        if (IS("slow")) assert(beeps == 3 && tones[1] == 40 && tones[2] == 600);
        if (IS("early")) assert(beeps == 2 && tones[1] == 600);
        if (IS("slow_cancel")) assert(beeps == 2 && tones[1] == 250);
        if (IS("off_unconfirmed")) assert(beeps == 4 && tones[3] == 250);
    }
    if (IS("status_ready") || IS("status_locked") || IS("short_status") || pause_wake) {
        assert(!reads && !stores && !notices && fetches == IS("pause_top"));
        if (IS("status_pause")) assert(!motion && timer > 0 && timer <= 600 && beeps == 3 && tones[2] == 80);
        else assert(timer == CHECK_S && motion == !IS("status_locked"));
        if (IS("pause_top")) assert(beeps == 2 && tones[1] == 600);
        if (IS("status_ready")) assert(beeps == 2 && notes[0] < notes[1]);
        if (IS("status_locked")) assert(beeps == 2 && notes[0] > notes[1]);
        if (IS("short_status")) assert(!beeps);
        printf("interaction %-14s PASSED\n", scenario);
        exit(0);
    }
    if (timer_wake) {
        assert(timer == CHECK_S && motion && last == SNAP_CAPTION_NONE && !notices && !fetches);
        puts("interaction guard_resume   PASSED");
        exit(0);
    }
    if ((IS("guard") || IS("status_pause") || IS("pause_top")) && timer == CHECK_S) {
        assert(motion && !notices && !beeps);
        ms = 0;
        app_main();
        abort();
    }
    if (IS("guard") || IS("status_pause") || IS("pause_top")) {
        assert(!motion && timer == 600 && !notices && !beeps);
        timer_wake = IS("guard");
        pause_wake = !timer_wake;
        ms = 0;
        app_main();
        abort();
    }
    assert(mounts == unmounts);
    if (IS("page_bad") || IS("page_end")) assert(!pages && !positions && !fetches && reads == 1 && beeps == 1);
    if (IS("page_pair")) assert(pages == 2 && positions == 2 && !fetches);
    if (IS("previous") || IS("next") || IS("page_held") || IS("history_offline") || IS("history_top"))
        assert(pages == 1 && positions == 1 && !saved && fetches == IS("history_top"));
    if (IS("down_chord")) assert(!reads && !fetches && !pairs && beeps == 2);
    if (IS("busy_down")) assert(!reads && !stores && fetches == 1 && beeps == 2);
    if (IS("retry_save") || IS("upgrade")) assert(stores == 1 && !fixes && !saved && positions == 1);
    if (IS("write_fail") || IS("no_card")) assert(fixes == 1 && beeps == 2 && tones[1] == 450);
    if (IS("no_card")) assert(!mounts && !stores);
    if (fixes && !IS("no_card")) assert(stores == 1);
    assert(timer == CHECK_S && motion == (paired && !locked) && !developing);
    if (IS("guide") || IS("cancel")) assert(notices && !paired && last == SNAP_CAPTION_NONE);
    if (IS("pair")) assert(paired && last == SNAP_CAPTION_PAIRED && beeps == 2);
    if (IS("timeout")) assert(!paired && last == SNAP_CAPTION_PAIR_TIMEOUT);
    if (IS("combo_abort")) assert(!fetches && !locked && !pairs && !beeps);
    if (IS("locked_key") || IS("busy_key")) assert(fetches == 1 && beeps == 2 && locked == IS("locked_key"));
    if (IS("pair_missing")) assert(last == SNAP_CAPTION_PAIR_MISSING && !saved);
    if (IS("pair_reject")) assert(last == SNAP_CAPTION_PAIR_REJECTED && !saved);
    if (IS("pair_save")) assert(last == SNAP_CAPTION_SAVE_FAILED && !saved);
    if (IS("first_invalid")) assert(last == SNAP_CAPTION_INVALID);
    if (IS("first_missing")) assert(last == SNAP_CAPTION_NOT_FOUND);
    if (IS("first_off")) assert(last == SNAP_CAPTION_CAMERA_OFF);
    if (IS("invalid") || IS("first_invalid")) assert(notes[1] > notes[2] && notes[2] > notes[3]);
    if (IS("cancel_wait") || IS("first_cancel") || IS("cancel_late") || IS("cancel_decode")) {
        assert(fetches == 1 && !saved && !stores && beeps == 2 && notes[1] == 1600 && tones[1] == 250);
        assert(decoded == IS("cancel_decode"));
        if (IS("first_cancel")) assert(last == SNAP_CAPTION_PAIRED);
    }
    if (IS("cancel_retry")) assert(fetches == 2 && beeps == 5 && notes[1] == 1600);
    if (IS("recharge")) assert(fetches == 1 && beeps == 5 && tones[0] == 600 && tones[1] == 600);
    if (IS("charging")) assert(fetches == 1 && beeps == 3);
    if (IS("first_error")) assert(last == SNAP_CAPTION_NO_JPEG && !saved && beeps == 4);
    if (IS("first_repeat")) {
        assert(seen[SNAP_CAPTION_FETCHING] && seen[SNAP_CAPTION_WAITING] && fetches == 2);
        assert(beeps == 5 && tones[3] == 60 && tones[4] == 600);
    }
    if (IS("low") || IS("first_low") || IS("low_missing") || IS("low_corrupt")) {
        assert(!pairs && !fetches && beeps == 2 && tones[0] == 600 && tones[1] == 600);
        assert(!positions && !stores && !reads && pages == IS("low"));
        assert(marked == (IS("low") || IS("first_low")));
        if (IS("first_low")) assert(last == SNAP_CAPTION_LOW_BATTERY && !mounts);
        if (IS("low_missing")) assert(!mounts);
        if (IS("low_corrupt")) assert(reloads && !decoded);
    }
    if (IS("warn_print") || IS("low_missing")) assert(traces == 1);
    if (IS("recharge")) assert(traces == 2);
    if (IS("warn_print")) assert(marked && !pages && !reloads && mark_writes == 1);
    if (IS("recharge")) assert(!marked && mark_writes == 2 && reloads == 1);
    if (IS("previous")) assert(marked && mark_writes == 1 && !reloads);
    if (IS("duplicate") || IS("motion") || IS("legacy"))
        assert(fetches == 1 && !saved && beeps == 2 && tones[0] == 60 && tones[1] == 600);
    if (IS("offline") || IS("invalid") || IS("jpeg") || IS("interrupted") || IS("decode_error") || IS("retry")) {
        assert(tones[0] == 60 && tones[1] == 250 && tones[2] == 250 && tones[3] == 250);
        if (!IS("retry")) assert(!saved && beeps == 4);
    }
    if (IS("shake_lock")) assert(locked && beeps == 2 && !fetches);
    if (IS("download")) assert(seen[SNAP_CAPTION_REST] && notices == 1 && beeps == 3);
    if (IS("retry")) assert(fetches == 2 && beeps == 7);
    if (swap) {
        assert(tones[0] == 250 && !fetches && !locked);
        if (IS("abort") || IS("expire")) assert(!pairs);
        if (IS("swap_retry")) assert(pairs == 2 && beeps == 8);
        if (IS("swap_cancel")) assert(pairs == 1);
        if (IS("swap") || IS("swap_retry") || IS("swap_legacy")) assert(saved == 1 && tones[beeps-1] == 60);
        else assert(!saved && tones[beeps-1] == 250);
    }
    if (print && !IS("download") && !IS("first_repeat")) assert(!notices);
    if (IS("warn_print") || IS("download") || IS("retry") || IS("first_repeat") || IS("cancel_retry") || IS("recharge") || IS("charging")) assert(fixes == 1 && saved == 1);
    else if (!IS("no_card") && !IS("write_fail")) assert(!fixes);
    if (!paired) assert(!fetches);
    printf("interaction %-14s PASSED\n", scenario);
    exit(0);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    scenario = argv[1];
    marked = IS("timer_clear") || IS("timer_charge") || IS("timer_same") ||
             IS("timer_hold") || IS("timer_error");
    print = paired = !IS("guide") && !IS("pair") && !IS("cancel") && !IS("timeout");
    if (!strncmp(scenario, "pair_", 5)) print = paired = false;
    if (!strncmp(scenario, "first_", 6)) print = false;
    if (IS("history_offline")) paired = false;
    swap = IS("abort") || IS("expire") || !strncmp(scenario, "swap", 4);
    app_main();
    return 1;
}
