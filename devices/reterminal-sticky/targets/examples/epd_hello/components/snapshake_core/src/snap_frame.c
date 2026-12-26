#include "snapshake_core.h"

#include <string.h>

bool snap_image_valid(const snap_image_t *img)
{
    if (!img || !img->luma) return false;
    return (img->width == SNAP_PHOTO_SHORT && img->height == SNAP_PHOTO_LONG) ||
           (img->width == SNAP_PHOTO_LONG && img->height == SNAP_PHOTO_SHORT);
}

/* A landscape photo is viewed with the panel turned counter-clockwise, so
 * its left edge is the panel top and the border ends up on the right. */
static void photo_to_panel(const snap_image_t *img, int x, int y, int *px, int *py)
{
    const bool landscape = img->width > img->height;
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

enum { TURN_180 = 3, TURN_90_CW = 6, TURN_270_CW = 8 };  /* EXIF orientation */

bool snap_fit_photo(const uint8_t *src, int width, int height, int orientation,
                    uint8_t *out, snap_image_t *img)
{
    if (!src || !out || !img || width <= 0 || height <= 0) return false;
    const bool sideways = width > height && (orientation == TURN_90_CW || orientation == TURN_270_CW);
    const int w = sideways ? height : width;
    const int h = sideways ? width : height;
    const bool portrait = h >= w;
    const int frame_w = portrait ? SNAP_PHOTO_SHORT : SNAP_PHOTO_LONG;
    const int frame_h = portrait ? SNAP_PHOTO_LONG : SNAP_PHOTO_SHORT;
    if (w > frame_w || h > frame_h) return false;

    memset(out, 0xFF, SNAP_PHOTO_PIXELS);
    uint8_t *corner = out + (frame_h - h) / 2 * frame_w + (frame_w - w) / 2;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int sx = x, sy = y;
            if (sideways) {
                sx = orientation == TURN_90_CW ? y : width - 1 - y;
                sy = orientation == TURN_90_CW ? height - 1 - x : x;
            } else if (orientation == TURN_180) {
                sx = width - 1 - x;
                sy = height - 1 - y;
            }
            corner[y * frame_w + x] = src[sy * width + sx];
        }
    }
    *img = (snap_image_t){.luma = out, .width = frame_w, .height = frame_h};
    return true;
}
