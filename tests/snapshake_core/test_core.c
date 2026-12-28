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
    const snap_image_t img = {flat, 480, 720, 0, 0};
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
    const snap_image_t bad = {flat, 721, 480, 0, 0};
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
    const snap_metadata_t meta = {.orientation = orientation};
    if (!snap_fit_photo(src, w, h, &meta, out, &img)) {
        CHECK(false, "%dx%d orientation %d rejected", w, h, orientation);
        return;
    }
    CHECK(img.width == out_w && img.height == out_h, "%dx%d orientation %d gave %dx%d", w, h, orientation,
          img.width, img.height);
    if (img.width != out_w || img.height != out_h) return;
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
    check_fit(720, 480, 1, 624, 416, upright);
    check_fit(720, 480, 3, 624, 416, half);
    check_fit(720, 480, 6, 432, 648, cw);
    check_fit(720, 480, 8, 432, 648, ccw);
    check_fit(480, 720, 6, 432, 648, upright);  /* already upright */
    check_fit(480, 480, 1, 432, 432, upright);
    check_fit(640, 480, 8, 432, 576, ccw);
    check_fit(720, 404, 1, 720, 404, upright);
    static uint8_t out[SNAP_PHOTO_PIXELS];
    snap_image_t img;
    snap_metadata_t meta = {0};
    CHECK(!snap_fit_photo(out, 1920, 1280, &meta, out, &img), "large image accepted");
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


static uint8_t s_fitted[SNAP_PHOTO_PIXELS];
static const snap_metadata_t SAMPLE = {
    .city = "上海", .model = "RICOH GR IV", .exposure = "f/5.6   1/250s   ISO 400"
};

static void test_battery(const snap_image_t *img, const snap_metadata_t *meta, const char *name, const char *dir)
{
    static uint8_t marked[SNAP_GRAY4_BYTES];
    memcpy(marked, s_gray4, sizeof(marked));
    snap_render_label(img, meta, marked, true);
    const snap_notice_t area = snap_notice_area(img, meta);
    const int w = area.wide ? 800 : 480, h = area.wide ? 480 : 800;
    const int right = img->x + img->width;
    int icon = 0, text = 0, overlap = 0, edge = 0, top = h, bottom = 0;
    FILE *f = NULL;
    if (dir) {
        char path[512];
        snprintf(path, sizeof(path), "%s/battery_%s.pgm", dir, name);
        f = fopen(path, "wb");
        CHECK(f, "could not open %s", path);
        if (f) fprintf(f, "P5\n%d %d\n255\n", w, h);
    }
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const int col = area.wide ? 479 - y : x, row = area.wide ? x : y;
        const int v = tone_at(marked, col, row), old = tone_at(s_gray4, col, row);
        if (f) fputc(v * 85, f);
        if (v == old) continue;
        overlap += old != 3 || v != 0 || x < right - 98 || x >= right || y < img->y + img->height;
        edge += x == right - 1;
        if (y < top) top = y;
        if (y > bottom) bottom = y;
        if (x < right - 58) ++icon;
        else ++text;
    }
    if (f) fclose(f);
    CHECK(!overlap && edge && icon > 100 && text > 100, "battery %s: %d %d %d", name, icon, text, overlap);
    if (meta->model[0] || meta->city[0] || meta->exposure[0]) {
        const int height = (meta->model[0] || meta->city[0]) ? (area.wide ? 28 : 34) : (area.wide ? 20 : 24);
        CHECK(abs(top + bottom + 1 - 2 * area.y - height) <= 2, "not centred on first line: %s", name);
    } else {
        const int above = top - (img->y + img->height);
        const int below = h - 1 - bottom;
        CHECK(above >= 6 && below >= 6 && above <= below + 1, "no-caption margins %d, %d", above, below);
        if (img->y + img->height == h - 32) CHECK(above == 6 && below == 6, "short footer");
    }
}

static void test_print(const snap_image_t *source, const char *name, const char *dir)
{
    snap_image_t img;
    CHECK(snap_fit_photo(source->luma, source->width, source->height, &SAMPLE, s_fitted, &img), "fit");
    CHECK(snap_develop_plan(&img, PRESETS, s_plan, &s_work), "plan");
    memset(s_mono, 255, sizeof(s_mono));
    for (int i = 1; i <= PRESETS[0].steps; i++) snap_develop_step(&img, s_plan, i, s_mono);
    CHECK(snap_dither(&img, 2, s_tones, &s_work), "mono");
    const bool wide = img.width > img.height;
    const int w = wide ? 800 : 480, h = wide ? 480 : 800;
    int bad = 0;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const int u = x - img.x, v = y - img.y;
        const bool dark = u >= 0 && u < img.width && v >= 0 && v < img.height && !s_tones[v * img.width + u];
        bad += dark != black_at(s_mono, wide ? 479 - y : x, wide ? x : y);
    }
    CHECK(!bad, "%d misplaced mono pixels", bad);
    CHECK(snap_dither(&img, 4, s_tones, &s_work), "gray4");
    snap_render_gray4(&img, s_tones, s_gray4);
    snap_render_label(&img, &SAMPLE, s_gray4, false);
    const snap_notice_t area = snap_notice_area(&img, &SAMPLE);
    int rows[3] = {0};
    FILE *f = NULL;
    if (dir) {
        char path[512];
        snprintf(path, sizeof(path), "%s/city_%s.pgm", dir, name);
        f = fopen(path, "wb");
        CHECK(f, "could not open %s", path);
        if (f) fprintf(f, "P5\n%d %d\n255\n", w, h);
    }
    bad = 0;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const int value = tone_at(s_gray4, wide ? 479 - y : x, wide ? x : y);
        if (f) fputc(value * 85, f);
        const int u = x - img.x, v = y - img.y;
        if (u >= 0 && u < img.width && v >= 0 && v < img.height) bad += value != s_tones[v * img.width + u];
        else if (value != 3) {
            bad += u < 0 || u >= img.width || y < area.y - 2 || y >= h - 4;
            rows[y < area.y + (wide ? 32 : 42) ? 0 : y < area.y + (wide ? 58 : 76) ? 1 : 2]++;
        }
    }
    if (f) fclose(f);
    test_battery(&img, &SAMPLE, name, dir);
    CHECK(!bad && rows[0] && rows[1] && rows[2], "%s misplaced pixels %d or missing text", name, bad);
    for (int c = 0; c < SNAP_CAPTION_COUNT; ++c) {
        snap_notice_frames(area, c, s_mono, s_before);
        int changes = 0, ink = 0;
        for (int y = 0; y < 800; ++y) for (int x = 0; x < 480; ++x) {
            ink += black_at(s_mono, x, y);
            if (black_at(s_mono, x, y) == black_at(s_before, x, y)) continue;
            changes++;
            bad += tone_at(s_gray4, x, y) != 3;
        }
        CHECK(!bad && changes == 184 * 24 && (!!ink == !!c), "notice %d on %s", c, name);
    }
}

static void test_aspects(void)
{
    static uint8_t src[SNAP_PHOTO_PIXELS];
    const int orientation[] = {1, 3, 6, 8};
    const int pads[] = {0, 0, 40, 120, 38};
    snap_image_t img;
    for (int a = SNAP_ASPECT_3_2; a <= SNAP_ASPECT_16_9; ++a) {
        const int dx = a == SNAP_ASPECT_16_9 ? 0 : pads[a], dy = a == SNAP_ASPECT_16_9 ? 38 : 0;
        memset(src, 6, sizeof(src));
        for (int i = dy; i < 480 - dy; ++i) memset(src + i * 720 + dx, 180, 720 - 2 * dx);
        snap_metadata_t m = SAMPLE;
        m.aspect = a;
        for (int j = 0; j < 4; ++j) {
            m.orientation = orientation[j];
            CHECK(snap_fit_photo(src, 720, 480, &m, s_fitted, &img), "aspect %d", a);
            const int sw = 720 - 2 * dx, sh = 480 - 2 * dy;
            const int error = j < 2 ? img.width * sh - img.height * sw : img.width * sw - img.height * sh;
            CHECK(abs(error) <= 360 && snap_image_valid(&img), "ratio %d rotation %d", a, m.orientation);
            int bars = 0;
            for (int i = 0; i < img.width * img.height; ++i) bars += s_fitted[i] != 180;
            CHECK(!bars, "remaining padding %d", bars);
            memset(s_gray4, 255, sizeof(s_gray4));
            snap_render_label(&img, &m, s_gray4, false);
            test_battery(&img, &m, "aspect", NULL);
            CHECK(img.x * 2 + img.width == (img.width > img.height ? 800 : 480) ||
                  img.x * 2 + img.width == (img.width > img.height ? 799 : 479), "not centred");
        }
        if (!pads[a]) continue;
        m.orientation = 1;
        m.aspect = SNAP_ASPECT_UNKNOWN;
        CHECK(snap_fit_photo(src, 720, 480, &m, s_fitted, &img) && s_fitted[0] == 6, "unknown cropped");
        m.aspect = a;
        src[sizeof(src) - 1] = 80;
        CHECK(snap_fit_photo(src, 720, 480, &m, s_fitted, &img) && s_fitted[0] == 6, "asymmetric cropped");
        memset(src, 0, sizeof(src));
        CHECK(snap_fit_photo(src, 720, 480, &m, s_fitted, &img) && img.width == 528, "black scene cropped");
    }
    snap_notice_frames((snap_notice_t){.version = 2}, SNAP_CAPTION_FAILED, s_mono, s_before);
    CHECK(!memcmp(s_mono, s_before, SNAP_MONO_BYTES), "unknown area updated");
}


static void test_optional_fields(void)
{
    static uint8_t src[SNAP_PHOTO_PIXELS];
    memset(src, 140, sizeof(src));
    for (int mask = 0; mask < 8; ++mask) {
        snap_metadata_t m = SAMPLE;
        if (!(mask & 1)) m.city[0] = 0;
        if (!(mask & 2)) m.model[0] = 0;
        if (!(mask & 4)) m.exposure[0] = 0;
        const int lines = !!(mask & 1) + !!(mask & 2) + !!(mask & 4);
        for (int k = 0; k < 4; ++k) {
            const int h = k >= 2 ? 404 : 480;
            m.orientation = k % 2 ? 6 : 1;
            snap_image_t img;
            CHECK(snap_fit_photo(src, 720, h, &m, s_fitted, &img), "fields %d", mask);
            const snap_notice_t area = snap_notice_area(&img, &m);
            CHECK(area.y >= img.y + img.height, "notice over photo");
            memset(s_gray4, 255, sizeof(s_gray4));
            snap_render_label(&img, &m, s_gray4, false);
            snap_notice_frames(area, SNAP_CAPTION_PAIRING, s_mono, s_before);
            int ink = 0, overlap = 0;
            for (int i = 0; i < SNAP_GRAY4_BYTES; ++i) {
                ink += s_gray4[i] != 255;
                const uint8_t diff = s_mono[i / 2] ^ s_before[i / 2];
                if (diff & (i % 2 ? 15 : 240)) overlap += s_gray4[i] != 255;
            }
            test_battery(&img, &m, "optional fields", NULL);
            if (mask == 7) {
                snap_metadata_t long_line = m;
                memset(long_line.exposure, '8', sizeof(long_line.exposure) - 1);
                memset(s_gray4, 255, sizeof(s_gray4));
                snap_render_label(&img, &long_line, s_gray4, false);
                test_battery(&img, &long_line, "long exposure", NULL);
            }
            CHECK(!overlap && (ink > 0) == (lines > 0), "fields %d, case %d, overlap %d", mask, k, overlap);
        }
    }
    puts("4 ratios x 4 rotations, 8 label combinations x 4 layouts passed");
}

static void test_intro(const char *dir)
{
    static uint8_t frame[SNAP_MONO_BYTES], guide[SNAP_MONO_BYTES];
    snap_intro_frame(SNAP_CAPTION_NONE, guide);
    for (int c = SNAP_CAPTION_NONE; c < SNAP_CAPTION_COUNT; ++c) {
        snap_intro_frame(c, frame);
        CHECK(!memcmp(guide + 190 * 60, frame + 190 * 60, 160 * 60), "camera changed %d", c);
        CHECK(!c || memcmp(guide + 455 * 60, frame + 455 * 60, 190 * 60), "missing prompt %d", c);
        for (int y = 0; y < 800; ++y)
            CHECK(frame[y * 60] == 255 && frame[y * 60 + 59] == 255, "intro margin %d", c);
        if (!dir) continue;
        char path[512];
        snprintf(path, sizeof(path), "%s/intro_%02d.pbm", dir, c);
        FILE *f = fopen(path, "wb");
        if (!f) continue;
        fprintf(f, "P4\n480 800\n");
        for (int i = 0; i < SNAP_MONO_BYTES; ++i) fputc(frame[i] ^ 255, f);
        fclose(f);
    }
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
        test_print(&img, NAMES[n], argc > 3 ? argv[3] : NULL);
        if (img.width == 480 && img.height == 720) {
            snap_image_t square;
            snap_metadata_t m = SAMPLE;
            m.city[0] = 0;
            CHECK(snap_fit_photo(img.luma + 120 * 480, 480, 480, &m, s_fitted, &square), "fit square");
            CHECK(snap_dither(&square, 4, s_tones, &s_work), "square gray4");
            snap_render_gray4(&square, s_tones, s_gray4);
            snap_render_label(&square, &m, s_gray4, false);
            test_battery(&square, &m, "square", argc > 3 ? argv[3] : NULL);
        }
        test_pgm_errors(file[n], len);
    }
    test_intro(argc > 3 ? argv[3] : NULL);
    test_fit();
    test_aspects();
    test_optional_fields();
    test_captions(argc > 3 ? argv[3] : NULL);
    test_flat_and_invalid();
    puts(s_failures ? "FAILED" : "PASSED");
    return s_failures != 0;
}
