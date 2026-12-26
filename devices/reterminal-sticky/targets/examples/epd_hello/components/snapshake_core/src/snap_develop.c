#include "snapshake_core.h"

#include <string.h>

/* Tone mapping applied before dithering, same as the prototype. */
#define TONE_OFFSET 0.02f
#define TONE_RANGE  0.94f
/* Pixels this bright or brighter are all treated as equally late. */
#define DARKNESS_GAIN 1.6f
/* Trim the sparse head and tail so no step is close to empty. */
#define TRIM_HEAD 0.004f
#define TRIM_TAIL 0.996f

static float clamp01(float v)
{
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

static void load_row(const snap_image_t *img, int y, float *row)
{
    const uint8_t *src = img->luma + (size_t)y * img->width;
    for (int x = 0; x < img->width; x++) {
        row[x] = clamp01((src[x] / 255.0f - TONE_OFFSET) / TONE_RANGE);
    }
}

bool snap_dither(const snap_image_t *img, int levels, uint8_t *out, snap_work_t *work)
{
    if (!snap_image_valid(img) || !out || !work || (levels != 2 && levels != 4)) return false;
    const int w = img->width, h = img->height;
    const float top = (float)(levels - 1);
    float *cur = work->rows[0], *next = work->rows[1];
    load_row(img, 0, cur);
    for (int y = 0; y < h; y++) {
        const bool has_next = y + 1 < h;
        if (has_next) load_row(img, y + 1, next);
        for (int x = 0; x < w; x++) {
            const float scaled = cur[x] * top + 0.5f;
            const int tone = scaled <= 0.0f ? 0 : scaled >= top ? levels - 1 : (int)scaled;
            const float err = (cur[x] - tone / top) / 16.0f;
            *out++ = (uint8_t)tone;
            if (x + 1 < w) cur[x + 1] += err * 7.0f;
            if (!has_next) continue;
            if (x) next[x - 1] += err * 3.0f;
            next[x] += err * 5.0f;
            if (x + 1 < w) next[x + 1] += err;
        }
        float *swap = cur;
        cur = next;
        next = swap;
    }
    return true;
}

/* Repeatable noise in 0..1 per grain cell; a hash avoids a noise buffer. */
static float cell_noise(uint32_t cell)
{
    uint32_t n = cell + 0x9E3779B9u;
    n = (n ^ (n >> 16)) * 0x85EBCA6Bu;
    n = (n ^ (n >> 13)) * 0xC2B2AE35u;
    n ^= n >> 16;
    return (float)(n >> 8) / 16777216.0f;
}

/* When a black pixel appears, 0..1: low rows first, dark areas and lucky
 * grains ahead of the rest. */
static float appearance(const snap_image_t *img, const snap_develop_params_t *p, int x, int y)
{
    const float band = p->band_pct / 100.0f, grain = p->grain_pct / 100.0f;
    const int cells_per_row = (img->width + p->grain_px - 1) / p->grain_px;
    const uint32_t cell = (uint32_t)(y / p->grain_px) * cells_per_row + x / p->grain_px;
    const float brightness = clamp01(img->luma[(size_t)y * img->width + x] / 255.0f * DARKNESS_GAIN);
    const float late = (1.0f - grain) * brightness + grain * cell_noise(cell);
    const float rise = (float)(img->height - 1 - y) / img->height;
    return (rise + late * band) / (1.0f + band);
}

static float percentile(const uint32_t *hist, float count)
{
    uint32_t seen = 0;
    int bin = 0;
    while (bin < SNAP_HIST_BINS - 1 && (float)(seen += hist[bin]) < count) bin++;
    return bin / 1000.0f;
}

static bool params_valid(const snap_develop_params_t *p)
{
    return p && p->steps >= 1 && p->steps <= SNAP_STEPS_MAX && p->grain_pct <= 100 && p->grain_px >= 1;
}

bool snap_develop_plan(const snap_image_t *img, const snap_develop_params_t *params,
                       uint8_t *plan, snap_work_t *work)
{
    if (!params_valid(params) || !snap_dither(img, 2, plan, work)) return false;
    const int w = img->width, h = img->height;
    uint32_t black = 0;
    memset(work->hist, 0, sizeof(work->hist));
    for (int y = 0, i = 0; y < h; y++) {
        for (int x = 0; x < w; x++, i++) {
            if (plan[i]) continue;
            work->hist[(int)(appearance(img, params, x, y) * 1000.0f)]++;
            black++;
        }
    }
    const float lo = percentile(work->hist, black * TRIM_HEAD);
    const float hi = percentile(work->hist, black * TRIM_TAIL);
    const float scale = params->steps / (hi - lo > 0.001f ? hi - lo : 0.001f);
    for (int y = 0, i = 0; y < h; y++) {
        for (int x = 0; x < w; x++, i++) {
            if (plan[i]) {
                plan[i] = 0;
                continue;
            }
            const float pos = (appearance(img, params, x, y) - lo) * scale;
            const int step = pos <= 0.0f ? 1 : (int)pos + 1;
            plan[i] = (uint8_t)(step > params->steps ? params->steps : step);
        }
    }
    return true;
}
