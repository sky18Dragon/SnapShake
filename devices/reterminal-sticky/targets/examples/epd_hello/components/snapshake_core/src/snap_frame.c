#include "snapshake_core.h"

#include <string.h>

bool snap_image_valid(const snap_image_t *img)
{
    if (!img || !img->luma) return false;
    const bool wide = img->width > img->height;
    const int width = wide ? SNAP_PANEL_H : SNAP_PANEL_W;
    const int height = wide ? SNAP_PANEL_W : SNAP_PANEL_H;
    return img->width > 0 && img->height > 0 && img->width <= SNAP_PHOTO_LONG && img->height <= SNAP_PHOTO_LONG &&
           img->x >= 0 && img->x <= width - img->width && img->y >= 0 && img->y <= height - img->height;
}

/* View a landscape print with the panel turned counter-clockwise. */
static void photo_to_panel(const snap_image_t *img, int x, int y, int *px, int *py)
{
    const bool landscape = img->width > img->height;
    x += img->x;
    y += img->y;
    *px = landscape ? SNAP_PANEL_W - 1 - y : x;
    *py = landscape ? x : y;
}

static void set_black(uint8_t *mono, int x, int y)
{
    mono[y * (SNAP_PANEL_W / 8) + x / 8] &= (uint8_t)~(0x80 >> (x & 7));
}

static void set_tone(uint8_t *gray4, int x, int y, uint8_t tone)
{
    const int shift = 6 - 2 * (x & 3);
    uint8_t *byte = &gray4[y * (SNAP_PANEL_W / 4) + x / 4];
    *byte = (uint8_t)((*byte & ~(3 << shift)) | tone << shift);
}

int snap_develop_step(const snap_image_t *img, const uint8_t *plan, int step, uint8_t *mono)
{
    int changed = 0;
    for (int y = 0; y < img->height; y++) {
        for (int x = 0; x < img->width; x++) {
            if (*plan++ != step) continue;
            int px, py;
            photo_to_panel(img, x, y, &px, &py);
            set_black(mono, px, py);
            changed++;
        }
    }
    return changed;
}

void snap_render_gray4(const snap_image_t *img, const uint8_t *tones, uint8_t *gray4)
{
    memset(gray4, 0xFF, SNAP_GRAY4_BYTES);
    for (int y = 0; y < img->height; y++) {
        for (int x = 0; x < img->width; x++) {
            int px, py;
            photo_to_panel(img, x, y, &px, &py);
            set_tone(gray4, px, py, *tones++);
        }
    }
}

/* GR IV 1.20 pads all four aspect ratios to 720x480 before rotation.
 * Limit detection to the known strips. Don't chase black pixels into the scene.
 * Require a transition at both inner edges as well as two near-black strips. */
static bool has_padding(const uint8_t *src, int pad, bool rows)
{
    const int count = rows ? 480 : 720;
    const int length = rows ? 720 : 480;
    const int stride = rows ? 720 : 1;
    const int step = rows ? 1 : 720;
    for (int side = 0; side < 2; ++side) {
        const int start = side ? (count - 1) * stride : 0;
        const int delta = side ? -stride : stride;
        int light = 0;
        for (int i = 0; i < length; ++i) {
            const uint8_t *p = src + start + i * step;
            for (int j = 0; j < pad; ++j) {
                if (p[j * delta] > 16) return false;
            }
            if (p[pad * delta] > 16) ++light;
        }
        if (light < length / 100) return false;
    }
    return true;
}

static int min_int(int a, int b) { return a < b ? a : b; }

/* Fixed point bilinear interpolation. The signed strides incorporate EXIF
 * rotation, avoiding an extra full-resolution buffer. */
static void resize(const uint8_t *src, int sw, int sh, int dx, int dy, uint8_t *dst, int w, int h)
{
    for (int y = 0; y < h; ++y) {
        const int v = h == 1 ? 0 : y * (sh - 1) * 256 / (h - 1);
        const int fy = v & 255;
        const uint8_t *row = src + (v >> 8) * dy;
        const uint8_t *next = src + min_int((v >> 8) + 1, sh - 1) * dy;
        for (int x = 0; x < w; ++x) {
            const int u = w == 1 ? 0 : x * (sw - 1) * 256 / (w - 1);
            const int fx = u & 255;
            const int a = (u >> 8) * dx, b = min_int((u >> 8) + 1, sw - 1) * dx;
            const int top = row[a] * (256 - fx) + row[b] * fx;
            const int bottom = next[a] * (256 - fx) + next[b] * fx;
            *dst++ = (uint8_t)((top * (256 - fy) + bottom * fy + 32768) >> 16);
        }
    }
}

static int label_count(const snap_metadata_t *m)
{
    return !!m->city[0] + !!m->model[0] + !!m->exposure[0];
}

static int label_gap(bool wide, int height)
{
    return wide ? 16 : (height < 480 ? 36 : 28);
}

snap_notice_t snap_notice_area(const snap_image_t *img, const snap_metadata_t *m)
{
    const bool wide = img->width > img->height;
    const int y = label_count(m) ? img->y + img->height + label_gap(wide, img->height)
                                 : (wide ? SNAP_PANEL_W : SNAP_PANEL_H) - 32;
    /* Keep room for the prompt even on very narrow portraits. */
    int right = img->x + img->width;
    if (img->width < 400) right = (wide ? SNAP_PANEL_H : SNAP_PANEL_W) - 24;
    return (snap_notice_t){.right = right, .y = y, .wide = wide, .version = 1};
}

bool snap_fit_photo(const uint8_t *src, int width, int height, const snap_metadata_t *m,
                    uint8_t *out, snap_image_t *img)
{
    if (!src || !out || !img || !m || width <= 0 || height <= 0 || width > SNAP_PHOTO_LONG ||
        height > SNAP_PHOTO_LONG || width * height > SNAP_PHOTO_PIXELS) return false;
    int sw = width, sh = height;
    if (width == 720 && height == 480) {
        const int pad = m->aspect == SNAP_ASPECT_4_3 ? 40 : m->aspect == SNAP_ASPECT_1_1 ? 120 :
                        m->aspect == SNAP_ASPECT_16_9 ? 38 : 0;
        const bool rows = m->aspect == SNAP_ASPECT_16_9;
        if (pad && has_padding(src, pad, rows)) {
            src += rows ? pad * width : pad;
            if (rows) sh -= 2 * pad;
            else sw -= 2 * pad;
        }
    }
    int dx = 1, dy = width;
    if (m->orientation == 3) {
        src += (sh - 1) * width + sw - 1;
        dx = -1;
        dy = -width;
    } else if (width >= height && (m->orientation == 6 || m->orientation == 8)) {
        const bool cw = m->orientation == 6;
        src += cw ? (sh - 1) * width : sw - 1;
        dx = cw ? -width : width;
        dy = cw ? 1 : -1;
        const int tmp = sw;
        sw = sh;
        sh = tmp;
    }

    const int lines = label_count(m);
    const bool wide = sw > sh;
    const int pw = wide ? SNAP_PANEL_H : SNAP_PANEL_W, ph = wide ? SNAP_PANEL_W : SNAP_PANEL_H;
    static const int limits[2][4] = {{720, 688, 656, 624}, {416, 404, 378, 352}};
    const int max_w = wide ? SNAP_PHOTO_LONG : 432, max_h = limits[wide][lines];
    int w = max_w, h = max_h;
    if (sw * max_h > sh * max_w) h = (max_w * sh + sw / 2) / sw;
    else w = (max_h * sw + sh / 2) / sh;
    if (w <= 0 || h <= 0 || (w > h) != wide) return false;

    const int first = m->city[0] || m->model[0] ? (wide ? 28 : 34) : (wide ? 20 : 24);
    const int label = lines ? label_gap(wide, h) + first + (lines - 1) * (wide ? 26 : 34) : 0;
    const int y = lines ? (ph - h - label) * 45 / 100 : (ph - h) / 2;
    *img = (snap_image_t){.luma = out, .width = w, .height = h, .x = (pw - w) / 2, .y = y};
    resize(src, sw, sh, dx, dy, out, w, h);
    return true;
}
