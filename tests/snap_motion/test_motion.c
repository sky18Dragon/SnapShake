/* Host tests for snap_motion with synthetic motion. They pin the intended
 * behaviour; real shakes and walks still have to be measured on the device. */
#include "snap_motion.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int s_failures;
#define CHECK(cond, ...) do { if (!(cond)) { s_failures++; \
    printf("FAIL line %d %s: ", __LINE__, #cond); printf(__VA_ARGS__); puts(""); } } while (0)

#define PI 3.14159265f
#define SAMPLE_MS 10

static float noise(float g) { return g * ((float)rand() / (float)RAND_MAX * 2.0f - 1.0f); }

typedef struct { float hz, g, phase, harmonic_g, noise_g; snap_accel_t axis, gravity; } motion_t;

static snap_accel_t at(const motion_t *m, float t)
{
    const float w = 2.0f * PI * m->hz * t + m->phase;
    const float v = m->g * sinf(w) + m->harmonic_g * sinf(2.0f * w + 0.7f);
    return (snap_accel_t){m->gravity.x + v * m->axis.x + noise(m->noise_g),
                          m->gravity.y + v * m->axis.y + noise(m->noise_g),
                          m->gravity.z + v * m->axis.z + noise(m->noise_g)};
}

/* Time until recognised, or -1. */
static int run(const motion_t *m, int duration_ms)
{
    snap_shake_t s = {0};
    for (int t = 0; t < duration_ms; t += SAMPLE_MS) {
        if (snap_shake_update(&s, at(m, (float)t / 1000.0f), (uint32_t)(t + 5000))) return t;
    }
    return -1;
}

static const snap_accel_t AXES[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.577f, 0.577f, 0.577f}, {0.8f, -0.6f, 0}};
static const snap_accel_t POSES[] = {{0, 0, 1}, {1, 0, 0}, {0, -1, 0}, {0, 0.707f, 0.707f}};

static void test_shakes(void)
{
    int slowest = 0, runs = 0;
    for (float hz = 3.0f; hz <= 6.0f; hz += 0.5f) for (float g = 1.0f; g <= 3.0f; g += 0.5f)
    for (int a = 0; a < 5; a++) for (int p = 0; p < 4; p++) for (int ph = 0; ph < 8; ph++) {
        const motion_t m = {hz, g, (float)ph * PI / 4.0f, 0, 0.1f, AXES[a], POSES[p]};
        const int t = run(&m, SNAP_SHAKE_CONFIRM_MS);
        CHECK(t >= 0, "missed %.1f Hz %.1f g axis %d pose %d phase %d", (double)hz, (double)g, a, p, ph);
        if (t > slowest) slowest = t;
        runs++;
    }
    printf("shakes: %d recognised, slowest after %d ms\n", runs, slowest);
}

static void test_walking(void)
{
    int runs = 0;
    for (float hz = 1.5f; hz <= 2.2f; hz += 0.1f) for (float g = 0.2f; g <= 1.2f; g += 0.2f)
    for (int a = 0; a < 5; a++) for (int p = 0; p < 4; p++) {
        const motion_t m = {hz, g, 0, g * 0.3f, 0.15f, AXES[a], POSES[p]};
        const int t = run(&m, 60000);
        CHECK(t < 0, "walk %.1f Hz %.1f g axis %d pose %d fired at %d ms", (double)hz, (double)g, a, p, t);
        runs++;
    }
    printf("walking: %d minutes without a shake\n", runs);
}

static void test_other_motion(void)
{
    for (int kind = 0; kind < 4; kind++) {
        snap_shake_t s = {0};
        bool fired = false;
        for (int t = 0; t < 5000; t += SAMPLE_MS) {
            const float x = (float)t / 1000.0f;
            snap_accel_t a = {noise(0.05f), noise(0.05f), 1};
            if (kind == 1) a.x += 6.0f * expf(-x * 8.0f) * sinf(2 * PI * 30.0f * x);           /* knock */
            if (kind == 2) a = (snap_accel_t){sinf(3.0f * x), 0, cosf(3.0f * x)};               /* turned over */
            if (kind == 3) a.z += fmodf(x, 1.0f) < 0.03f ? 5.0f : 0.0f;                         /* tapped each second */
            fired |= snap_shake_update(&s, a, (uint32_t)t);
        }
        CHECK(!fired, "motion kind %d fired", kind);
    }
}

/* Still until begin_ms, then shaken. Returns the time recognised, or minus
 * the time given up. */
static int watch(int begin_ms, float g)
{
    const motion_t m = {4.0f, g, 0, 0, 0.05f, {1, 0, 0}, {0, 0, 1}};
    const motion_t still = {1.0f, 0, 0, 0, 0.05f, {1, 0, 0}, {0, 0, 1}};
    snap_shake_t s = {0};
    int t = 0;
    while (snap_shake_worth_watching(&s, 5000, (uint32_t)(5000 + t))) {
        const snap_accel_t a = at(t < begin_ms ? &still : &m, (float)t / 1000.0f);
        if (snap_shake_update(&s, a, (uint32_t)(5000 + t))) return t;
        t += SAMPLE_MS;
    }
    return -t;
}

static void test_watch(void)
{
    CHECK(watch(9999, 0) == -SNAP_SHAKE_CONFIRM_MS, "still: %d", watch(9999, 0));
    CHECK(watch(900, 2.0f) > SNAP_SHAKE_CONFIRM_MS, "late shake: %d", watch(900, 2.0f));
    /* Slow swings keep it watching, but never longer than the limit. */
    const motion_t walk = {1.8f, 1.0f, 0, 0, 0.05f, {0, 0, 1}, {0, 0, 1}};
    snap_shake_t s = {0};
    int t = 0;
    for (; snap_shake_worth_watching(&s, 0, (uint32_t)t); t += SAMPLE_MS) {
        CHECK(!snap_shake_update(&s, at(&walk, (float)t / 1000.0f), (uint32_t)t), "walk fired at %d", t);
    }
    CHECK(t == SNAP_SHAKE_WATCH_MS, "walk watched for %d ms", t);
}

static void test_rest(void)
{
    snap_rest_t r = {0};
    int at_ms = -1;
    for (int t = 0; t < 4000 && at_ms < 0; t += SAMPLE_MS) {
        const float shake = t < 1500 ? sinf((float)t / 30.0f) : 0.0f;
        if (snap_rest_update(&r, (snap_accel_t){shake + noise(0.02f), 0, 1}, (uint32_t)t)) at_ms = t;
    }
    CHECK(at_ms >= 2490 && at_ms <= 2700, "rest reported at %d ms", at_ms);
}

static void test_wake_guard(void)
{
    snap_wake_guard_t g = {0};
    for (int i = 0; i < 4; i++) CHECK(!snap_wake_guard_false(&g, 100 + (uint32_t)i * 60), "%d", i);
    CHECK(snap_wake_guard_false(&g, 400), "fifth within ten minutes");
    CHECK(!snap_wake_guard_false(&g, 410), "restarts after a pause");
    g = (snap_wake_guard_t){0};
    for (int i = 0; i < 50; i++) CHECK(!snap_wake_guard_false(&g, (uint32_t)i * 200), "sparse %d", i);
}

/* Events seen while the key is held for held_ms, from t = 100 ms. */
static void check_press(int held_ms, int want_short, int want_long)
{
    snap_press_t p = {0};
    int seen[3] = {0};
    for (int t = 0; t < held_ms + 500; t += SAMPLE_MS) {
        seen[snap_press_update(&p, t >= 100 && t < 100 + held_ms, (uint32_t)t, 2000)]++;
    }
    CHECK(seen[SNAP_PRESS_SHORT] == want_short && seen[SNAP_PRESS_LONG] == want_long,
          "held %d ms: %d short, %d long", held_ms, seen[SNAP_PRESS_SHORT], seen[SNAP_PRESS_LONG]);
}

static void test_press(void)
{
    check_press(50, 1, 0);
    check_press(1990, 1, 0);
    check_press(2100, 0, 1);
    check_press(6000, 0, 1);
}

static void test_keys(void)
{
    snap_keys_t k = {.top = {.down = true}};  /* wake already released */
    CHECK(snap_keys_update(&k, false, false, 100) == SNAP_KEY_TOP, "lost wake press");
    k = (snap_keys_t){.top = {.down = true}};
    for (unsigned i = 100; i < 3100; i += 10)
        CHECK(snap_keys_update(&k, true, true, i) == SNAP_KEY_NONE, "combo fired at %u", i);
    CHECK(snap_keys_update(&k, true, true, 3100) == SNAP_KEY_SWAP, "swap");
    CHECK(snap_keys_update(&k, true, false, 5400) == SNAP_KEY_NONE, "lock from combo");
    CHECK(snap_keys_update(&k, false, false, 5500) == SNAP_KEY_NONE, "print from combo");
    CHECK(snap_keys_update(&k, true, false, 6000) == SNAP_KEY_NONE, "top");
    CHECK(snap_keys_update(&k, true, false, 8000) == SNAP_KEY_LOCK, "lock");
    CHECK(snap_keys_update(&k, false, false, 8030) == SNAP_KEY_NONE, "lock release");
    for (int release = 0; release < 2; ++release) {
        CHECK(snap_keys_update(&k, false, true, 9000) == SNAP_KEY_NONE, "down");
        CHECK(snap_keys_update(&k, true, true, 9100) == SNAP_KEY_NONE, "combo start");
        CHECK(snap_keys_update(&k, release, !release, 12099) == SNAP_KEY_NONE, "early release");
        CHECK(snap_keys_update(&k, false, false, 13000) == SNAP_KEY_NONE, "leaked event");
    }
    CHECK(snap_keys_update(&k, true, false, 14000) == SNAP_KEY_NONE, "next press");
    CHECK(snap_keys_update(&k, false, false, 14100) == SNAP_KEY_TOP, "next release");
}

int main(void)
{
    srand(1);
    test_shakes();
    test_walking();
    test_other_motion();
    test_watch();
    test_rest();
    test_wake_guard();
    test_press();
    test_keys();
    puts(s_failures ? "FAILED" : "PASSED");
    return s_failures != 0;
}
