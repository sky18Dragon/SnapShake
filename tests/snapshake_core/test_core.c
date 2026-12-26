/* Host tests for snapshake_core. Usage: test_core <portrait.pgm> <landscape.pgm> [outdir] */
#include "snapshake_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failures;
#define CHECK(cond, ...) do { if (!(cond)) { s_failures++; \
    printf("FAIL %s:%d %s: ", __FILE__, __LINE__, #cond); printf(__VA_ARGS__); puts(""); } } while (0)

static const snap_develop_params_t PRESETS[] = {
    {12, 20, 60, 1}, {14, 100, 35, 1}, {12, 55, 45, 1}, {12, 70, 80, 3}, {7, 80, 45, 1},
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
    long wrong = 0, luma = 0, tone = 0, border_black = 0;
    for (int i = 0; i < SNAP_PHOTO_PIXELS; i++) {
        const int x = i % img->width, y = i / img->width;
        wrong += tone_at(s_gray4, landscape ? 479 - y : x, landscape ? x : y) != s_tones[i];
        luma += img->luma[i];
        tone += s_tones[i] * 85;
    }
    for (int y = 720; y < 800; y++) for (int x = 0; x < 480; x++) border_black += tone_at(s_gray4, x, y) != 3;
    CHECK(wrong == 0, "%s: %ld gray pixels misplaced", name, wrong);
    CHECK(border_black == 0, "%s: border has %ld dark pixels", name, border_black);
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

/* A camera image of w x h whose stored corners are 10, 20 / 30, 40, grey 128
 * elsewhere. Checks the corners after fitting, clockwise from top left. */
static void check_fit(int w, int h, int orientation, int out_w, int out_h, const uint8_t want[4])
{
    static uint8_t src[SNAP_PHOTO_PIXELS], out[SNAP_PHOTO_PIXELS];
    memset(src, 128, sizeof(src));
    src[0] = 10;
    src[w - 1] = 20;
    src[(h - 1) * w] = 30;
    src[h * w - 1] = 40;
    snap_image_t img = {0};
    if (!snap_fit_photo(src, w, h, orientation, out, &img)) {
        CHECK(false, "%dx%d orientation %d rejected", w, h, orientation);
        return;
    }
    CHECK(img.width == out_w && img.height == out_h, "%dx%d orientation %d gave %dx%d", w, h, orientation,
          img.width, img.height);
    int left = out_w, right = -1, top = out_h, bottom = -1;
    for (int y = 0; y < out_h; y++) for (int x = 0; x < out_w; x++) {
        if (out[y * out_w + x] == 255) continue;
        if (x < left) left = x;
        if (x > right) right = x;
        if (y < top) top = y;
        if (y > bottom) bottom = y;
    }
    CHECK(left == out_w - 1 - right && top == out_h - 1 - bottom, "%dx%d not centred", w, h);
    const uint8_t got[4] = {out[top * out_w + left], out[top * out_w + right],
                            out[bottom * out_w + right], out[bottom * out_w + left]};
    CHECK(memcmp(got, want, 4) == 0, "%dx%d orientation %d corners %d %d %d %d", w, h, orientation,
          got[0], got[1], got[2], got[3]);
}

static void test_fit(void)
{
    const uint8_t upright[4] = {10, 20, 40, 30}, half[4] = {40, 30, 10, 20};
    const uint8_t cw[4] = {30, 10, 20, 40}, ccw[4] = {20, 40, 30, 10};
    check_fit(720, 480, 1, 720, 480, upright);
    check_fit(720, 480, 3, 720, 480, half);
    check_fit(720, 480, 6, 480, 720, cw);
    check_fit(720, 480, 8, 480, 720, ccw);
    check_fit(480, 720, 6, 480, 720, upright);  /* already upright */
    check_fit(480, 480, 1, 480, 720, upright);
    check_fit(640, 480, 8, 480, 720, ccw);
    check_fit(720, 404, 1, 720, 480, upright);
    static uint8_t out[SNAP_PHOTO_PIXELS];
    snap_image_t img;
    CHECK(!snap_fit_photo(out, 1920, 1280, 1, out, &img), "large image accepted");
}

/* Writes every caption as <outdir>/caption_NN.pbm to look at. */
static void test_captions(const char *dir)
{
    static uint8_t frame[SNAP_MONO_BYTES], prev[SNAP_MONO_BYTES];
    const int row = SNAP_PANEL_W / 8, border = SNAP_PHOTO_LONG * row;
    for (int c = SNAP_CAPTION_NONE; c <= SNAP_CAPTION_COUNT; c++) {
        snap_caption_frames((snap_caption_t)c, frame, prev);
        int ink = 0, outside = 0, wrong = 0, margin = 0;
        for (int i = 0; i < SNAP_MONO_BYTES; i++) {
            const int black = 8 - __builtin_popcount(frame[i]);
            if (i < border) {
                outside += black;
                wrong += frame[i] != prev[i];
            } else {
                ink += black;
                wrong += frame[i] != (uint8_t)~prev[i];
                if (i % row < 3 || i % row >= row - 3 || i < border + 8 * row || i >= SNAP_MONO_BYTES - 8 * row) margin += black;
            }
        }
        const bool text = c > SNAP_CAPTION_NONE && c < SNAP_CAPTION_COUNT;
        CHECK(outside == 0 && wrong == 0 && margin == 0, "caption %d: %d outside, %d wrong, %d in the margin", c,
              outside, wrong, margin);
        CHECK(text ? ink > 500 : ink == 0, "caption %d has %d black pixels", c, ink);
        if (!dir || !text) continue;
        char path[512];
        snprintf(path, sizeof(path), "%s/caption_%02d.pbm", dir, c);
        FILE *f = fopen(path, "wb");
        if (!f) continue;
        fprintf(f, "P4\n%d %d\n", SNAP_PANEL_W, SNAP_PANEL_H - SNAP_PHOTO_LONG);
        fwrite(prev + border, 1, SNAP_MONO_BYTES - border, f);  /* PBM: 1 = black */
        fclose(f);
    }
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
    test_fit();
        test_pgm_errors(file[n], len);
    }
    test_captions(argc > 3 ? argv[3] : NULL);
    test_flat_and_invalid();
    puts(s_failures ? "FAILED" : "PASSED");
    return s_failures != 0;
}
