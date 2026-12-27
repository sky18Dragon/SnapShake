#include <stdlib.h>
#include <string.h>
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
static bool paired, print, swap, timer_wake;
static bool decoded, developing;
static uint32_t tones[16];
static int fetches, pairs, fixes, notices, saved, beeps, locked;
static bsp_button_cb_t edge;
static snap_caption_t last;
static bool seen[SNAP_CAPTION_COUNT];

void vTaskDelay(uint32_t t) { ms += t; assert(ms < 120000); }
int64_t esp_timer_get_time(void) { return (int64_t)ms * 1000; }
esp_err_t codecraft_config_start(void) { return ESP_OK; }
esp_err_t nvs_open(const char *key, int mode, nvs_handle_t *n)
{ (void)key; (void)mode; *n = 1; return ESP_OK; }
esp_err_t nvs_commit(nvs_handle_t n) { (void)n; return ESP_OK; }
void nvs_close(nvs_handle_t n) { (void)n; }
esp_err_t nvs_get_blob(nvs_handle_t n, const char *key, void *out, size_t *size)
{
    (void)n;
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
    if (!strcmp(key, "printed")) {
        saved++;
        assert(!strcmp(in, IS("swap_legacy") ? "!" : swap || IS("pair") ? "" : "new"));
    }
    if (!strcmp(key, "lock")) locked++;
    return ESP_OK;
}
esp_err_t bsp_power_hold(void) { return ESP_OK; }
bsp_wake_t bsp_power_wake_source(void)
{ return timer_wake ? BSP_WAKE_TIMER : IS("guide") ? BSP_WAKE_RESET : (IS("guard") || IS("motion")) ? BSP_WAKE_MOTION : BSP_WAKE_KEY; }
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
{ *g = (bsp_gauge_t){.voltage_mv = IS("low") ? 3300 : 4000}; return ESP_OK; }
esp_err_t bsp_buzzer_tone(uint32_t hz, uint32_t t)
{ (void)hz; assert(beeps < 16); tones[beeps++] = t; vTaskDelay(t); return ESP_OK; }
esp_err_t bsp_button_init(bsp_button_cb_t cb, void *arg)
{ (void)arg; edge = cb; return ESP_OK; }
bool bsp_button_pressed(bsp_button_id_t id)
{
    if (swap) {
        if (ms < 3300) return id != BSP_BUTTON_UP;
        if (ms >= 3500 && ms < 3660 && !IS("expire"))
            return id == (IS("abort") ? BSP_BUTTON_DOWN : BSP_BUTTON_UP);
        if (IS("swap_retry") && ms >= 6000 && ms < 6170) return id == BSP_BUTTON_AI;
    }
    if (IS("shake_lock") && ms < 2100) return id == BSP_BUTTON_AI;
    if ((IS("retry") || IS("first_repeat")) && ms >= 3000 && ms < 3200) return id == BSP_BUTTON_AI;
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
    if (IS("timeout") || (IS("swap_retry") && pairs == 1)) return CAMERA_LINK_PAIR_TIMEOUT;
    paired = true;
    return CAMERA_LINK_OK;
}
camera_link_result_t camera_link_fetch(const char *known, camera_link_photo_t *p, camera_progress_fn progress)
{
    assert(paired && !strcmp(known, !print ? "" : fixes ? "new" : "old"));
    if (!print) assert(last == SNAP_CAPTION_CONNECTING);
    fetches++;
    if (IS("offline")) return CAMERA_LINK_OFF;
    if (IS("invalid")) return CAMERA_LINK_BOND_REJECTED;
    progress(CAMERA_PROGRESS_WAIT);
    if (IS("duplicate") || IS("motion") || IS("legacy") || fixes) return CAMERA_LINK_NO_NEW;
    if (IS("jpeg") || IS("first_error")) return CAMERA_LINK_NO_JPEG;
    progress(CAMERA_PROGRESS_DOWNLOAD);
    if (IS("interrupted") || (IS("retry") && fetches == 1)) return CAMERA_LINK_FAILED;
    *p = (camera_link_photo_t){.name = "new"};
    return CAMERA_LINK_OK;
}
esp_err_t photo_decode(const uint8_t *j, size_t len, const snap_metadata_t *m, snap_image_t *i)
{ (void)j; (void)len; (void)m; *i = (snap_image_t){0};
    if (IS("decode_error")) return ESP_FAIL;
    decoded = true;
    return ESP_OK; }
snap_notice_t snap_notice_area(const snap_image_t *i, const snap_metadata_t *m)
{ (void)i; (void)m; return (snap_notice_t){440, 618, 0, 1}; }
esp_err_t show_develop(const snap_image_t *i, const snap_metadata_t *m)
{ (void)i; (void)m; assert(decoded && !developing); developing = true; return ESP_OK; }
esp_err_t show_fix(void) { assert(developing); developing = false; print = true; fixes++; last = SNAP_CAPTION_NONE; return ESP_OK; }
void show_wait(void) {}
void show_intro(snap_caption_t s) { assert(!print && !developing); seen[last = s] = true; notices++; }
void show_caption(snap_caption_t s, snap_notice_t area)
{ assert(developing && s == SNAP_CAPTION_REST && area.right == 440 && area.y == 618); seen[last = s] = true; notices++; }

_Noreturn void bsp_power_sleep(bool motion, uint32_t timer)
{
    if (timer_wake) {
        assert(!timer && motion && last == SNAP_CAPTION_NONE && !notices && !fetches);
        puts("interaction guard_resume   PASSED");
        exit(0);
    }
    if (IS("guard") && !timer) {
        assert(motion && !notices && !beeps);
        ms = 0;
        app_main();
        abort();
    }
    if (IS("guard")) {
        assert(!motion && timer == 600 && !notices && !beeps);
        timer_wake = true;
        ms = 0;
        app_main();
        abort();
    }
    assert(!timer && motion == (paired && !locked) && !developing);
    if (IS("guide") || IS("cancel")) assert(notices && !paired && last == SNAP_CAPTION_NONE);
    if (IS("pair")) assert(paired && last == SNAP_CAPTION_PAIRED && beeps == 2);
    if (IS("timeout")) assert(!paired && last == SNAP_CAPTION_PAIR_TIMEOUT);
    if (IS("first_error")) assert(last == SNAP_CAPTION_NO_JPEG && !saved && beeps == 4);
    if (IS("first_repeat")) {
        assert(seen[SNAP_CAPTION_FETCHING] && seen[SNAP_CAPTION_WAITING] && fetches == 2);
        assert(beeps == 5 && tones[3] == 60 && tones[4] == 600);
    }
    if (IS("low")) assert(!pairs && !fetches && beeps == 2 && tones[0] == 600 && tones[1] == 600);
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
    if (IS("download") || IS("retry") || IS("first_repeat")) assert(fixes == 1 && saved == 1);
    else assert(!fixes);
    if (!paired) assert(!fetches);
    printf("interaction %-14s PASSED\n", scenario);
    exit(0);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    scenario = argv[1];
    print = paired = !IS("guide") && !IS("pair") && !IS("cancel") && !IS("timeout");
    if (IS("first_repeat") || IS("first_error")) print = false;
    swap = IS("abort") || IS("expire") || !strncmp(scenario, "swap", 4);
    app_main();
    return 1;
}
