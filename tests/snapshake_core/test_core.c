/* Host tests for snapshake_core. Usage: test_core <portrait.pgm> <landscape.pgm> [outdir] */
#include "snapshake_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failures;
#define CHECK(cond, ...) do { if (!(cond)) { s_failures++; \
    printf("FAIL %s:%d %s: ", __FILE__, __LINE__, #cond); printf(__VA_ARGS__); puts(""); } } while (0)

static const snap_develop_params_t PRESETS[] = {
    {14, 100, 35, 1}, {12, 55, 45, 1}, {12, 20, 60, 1}, {12, 70, 80, 3}, {7, 80, 45, 1},
    {1, 0, 0, 1}, {SNAP_STEPS_MAX, 150, 100, 6},
};
#define PRESET_COUNT (int)(sizeof(PRESETS) / sizeof(PRESETS[0]))
#define SHIPPED 5  /* the rest are parameter extremes */

static snap_work_t s_work;
static uint8_t s_plan[SNAP_PHOTO_PIXELS], s_tones[SNAP_PHOTO_PIXELS];
static uint8_t s_mono[SNAP_MONO_BYTES], s_before[SNAP_MONO_BYTES], s_gray4[SNAP_GRAY4_BYTES];

static bool black_at(const uint8_t *mono, int x, int y)
{
    return !(mono[y * 60 + x / 8] & (0x80 >> (x & 7)));
}

static int tone_at(const uint8_t *g, int x, int y)
{
    return g[y * 120 + x / 4] >> (6 - 2 * (x & 3)) & 3;
}

static void write_mono(const char *dir, const char *name, int step)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s_%02d.pgm", dir, name, step);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P5\n480 800\n255\n");
    for (int y = 0; y < 800; y++) for (int x = 0; x < 480; x++) fputc(black_at(s_mono, x, y) ? 38 : 226, f);
    fclose(f);
}

static void write_gray4(const char *dir, const char *name)
{
    static const uint8_t TONE[] = {38, 104, 164, 226};
    char path[512];
    snprintf(path, sizeof(path), "%s/%s_fixed.pgm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P5\n480 800\n255\n");
    for (int y = 0; y < 800; y++) for (int x = 0; x < 480; x++) fputc(TONE[tone_at(s_gray4, x, y)], f);
    fclose(f);
}

/* Mean height of the pixels of one step, 0 = photo bottom, 1 = top. */
static double mean_rise(const snap_image_t *img, int step)
{
    double sum = 0;
    int n = 0;
    for (int i = 0; i < SNAP_PHOTO_PIXELS; i++) {
        if (s_plan[i] == step) { sum += 1.0 - (double)(i / img->width) / img->height; n++; }
    }
    return n ? sum / n : -1;
}

static void test_develop(const snap_image_t *img, int preset, const char *name, const char *dir)
{
    const snap_develop_params_t *p = &PRESETS[preset];
    const bool landscape = img->width > img->height;
    CHECK(snap_dither(img, 2, s_tones, &s_work), "dither");
    CHECK(snap_develop_plan(img, p, s_plan, &s_work), "plan");
    memset(s_mono, 0xFF, sizeof(s_mono));
    snap_mark_mono(s_mono, preset + 1);
    int total = 0, smallest = SNAP_PHOTO_PIXELS;
    double last_rise = -1;
    for (int k = 1; k <= p->steps; k++) {
        memcpy(s_before, s_mono, sizeof(s_mono));
        const int changed = snap_develop_step(img, s_plan, k, s_mono);
        int turned = 0, whitened = 0;
        for (int i = 0; i < SNAP_MONO_BYTES; i++) {
            turned += __builtin_popcount((unsigned)(s_before[i] & ~s_mono[i] & 0xFF));
            whitened += __builtin_popcount((unsigned)(~s_before[i] & s_mono[i] & 0xFF));
        }
        CHECK(turned == changed, "%s preset %d step %d: %d vs %d", name, preset, k, turned, changed);
        CHECK(whitened == 0, "%s preset %d step %d whitened %d", name, preset, k, whitened);
        const double rise = mean_rise(img, k);
        CHECK(rise > last_rise || preset >= SHIPPED, "%s preset %d step %d does not move up", name, preset, k);
        last_rise = rise;
        total += changed;
        if (changed < smallest) smallest = changed;
        if (dir && preset == 0) write_mono(dir, name, k);
    }
    int expected = 0, wrong = 0;
    for (int i = 0; i < SNAP_PHOTO_PIXELS; i++) {
        const int x = i % img->width, y = i / img->width;
        const bool black = s_tones[i] == 0;
        expected += black;
        wrong += black_at(s_mono, landscape ? 479 - y : x, landscape ? x : y) != black;
    }
    CHECK(wrong == 0, "%s preset %d: %d final pixels differ from the dither", name, preset, wrong);
    CHECK(total == expected, "%s preset %d: %d vs %d", name, preset, total, expected);
    CHECK(smallest > 0, "%s preset %d has an empty step", name, preset);
    CHECK(preset >= SHIPPED || smallest * p->steps > total * 0.9, "%s preset %d is uneven", name, preset);
    printf("%-9s preset %d: %2d steps, %d black, smallest step %.1f%%\n", name, preset, p->steps, total,
           100.0 * smallest / total);
}

static void test_gray4(const snap_image_t *img, const char *name, const char *dir)
{
    const bool landscape = img->width > img->height;
    CHECK(snap_dither(img, 4, s_tones, &s_work), "dither");
    snap_render_gray4(img, s_tones, s_gray4);
    snap_mark_gray4(s_gray4, 2);
    long wrong = 0, luma = 0, tone = 0, border_black = 0;
    for (int i = 0; i < SNAP_PHOTO_PIXELS; i++) {
        const int x = i % img->width, y = i / img->width;
        wrong += tone_at(s_gray4, landscape ? 479 - y : x, landscape ? x : y) != s_tones[i];
        luma += img->luma[i];
        tone += s_tones[i] * 85;
    }
    for (int y = 720; y < 800; y++) for (int x = 0; x < 480; x++) border_black += tone_at(s_gray4, x, y) == 0;
    CHECK(wrong == 0, "%s: %ld gray pixels misplaced", name, wrong);
    CHECK(border_black == 2 * 12 * 12, "%s: border marks cover %ld", name, border_black);
    CHECK(labs(luma - tone) / SNAP_PHOTO_PIXELS < 8, "%s: mean tone off by %ld", name,
          labs(luma - tone) / SNAP_PHOTO_PIXELS);
    if (dir) write_gray4(dir, name);
}

static void test_flat_and_invalid(void)
{
    static uint8_t flat[SNAP_PHOTO_PIXELS];
    const snap_image_t img = {flat, 480, 720};
    snap_develop_params_t p = PRESETS[0];
    memset(flat, 255, sizeof(flat));
    CHECK(snap_develop_plan(&img, &p, s_plan, &s_work), "white plan");
    int black = 0;
    for (int i = 0; i < SNAP_PHOTO_PIXELS; i++) black += s_plan[i] != 0;
    CHECK(black == 0, "white photo has %d black pixels", black);
    memset(flat, 0, sizeof(flat));
    CHECK(snap_develop_plan(&img, &p, s_plan, &s_work), "black plan");
    for (int i = 0; i < SNAP_PHOTO_PIXELS; i++) black += s_plan[i] >= 1 && s_plan[i] <= p.steps;
    CHECK(black == SNAP_PHOTO_PIXELS, "black photo covers %d pixels", black);
    p.steps = 0;
    CHECK(!snap_develop_plan(&img, &p, s_plan, &s_work), "zero steps accepted");
    p = PRESETS[0];
    p.grain_px = 0;
    CHECK(!snap_develop_plan(&img, &p, s_plan, &s_work), "zero grain accepted");
    const snap_image_t bad = {flat, 100, 100};
    CHECK(!snap_dither(&bad, 2, s_tones, &s_work), "bad size accepted");
}

static void test_pgm_errors(const uint8_t *data, size_t len)
{
    snap_image_t img;
    CHECK(!snap_pgm_parse(data, len - 1, &img), "truncated pixels accepted");
    for (size_t n = 0; n < 16; n++) CHECK(!snap_pgm_parse(data, n, &img), "header cut at %zu accepted", n);
    const char *bad[] = {"P2\n480 720\n255\n",
                         "P5\n480 720\n65535\n", "P5\n99999999999 720\n255\n", "P5\n-1 720\n255\n"};
    for (size_t i = 0; i < 4; i++) CHECK(!snap_pgm_parse((const uint8_t *)bad[i], strlen(bad[i]), &img), "%zu", i);
}

int main(int argc, char **argv)
{
    static uint8_t file[2][SNAP_PHOTO_PIXELS + 64];
    static const char *NAMES[] = {"portrait", "landscape"};
    if (argc < 3) return 2;
    for (int n = 0; n < 2; n++) {
        FILE *f = fopen(argv[n + 1], "rb");
        const size_t len = f ? fread(file[n], 1, sizeof(file[n]), f) : 0;
        if (f) fclose(f);
        snap_image_t img;
        CHECK(snap_pgm_parse(file[n], len, &img), "%s", argv[n + 1]);
        if (s_failures) return 1;
        for (int p = 0; p < PRESET_COUNT; p++) test_develop(&img, p, NAMES[n], argc > 3 ? argv[3] : NULL);
        test_gray4(&img, NAMES[n], argc > 3 ? argv[3] : NULL);
        test_pgm_errors(file[n], len);
    }
    test_flat_and_invalid();
    puts(s_failures ? "FAILED" : "PASSED");
    return s_failures != 0;
}
