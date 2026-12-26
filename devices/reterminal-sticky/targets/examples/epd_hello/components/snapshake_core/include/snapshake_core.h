/*
 * SnapShake image core: dithering, bottom-up develop plan and panel layout.
 *
 * Plain C without ESP-IDF or heap use, so it also runs in host tests.
 * The caller owns every buffer. Algorithm reference: 方案.md section 3 and
 * prototype.html (developPlan / dither).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Logical panel, portrait. The photo fills one end, the caption border the
 * remaining 80 px: below a portrait photo, right of a landscape photo. */
#define SNAP_PANEL_W      480
#define SNAP_PANEL_H      800
#define SNAP_PHOTO_SHORT  480
#define SNAP_PHOTO_LONG   720
#define SNAP_PHOTO_PIXELS (SNAP_PHOTO_SHORT * SNAP_PHOTO_LONG)

/* Mono: 1 bpp, 1 = white. Gray4: 2 bpp, 0 = black ... 3 = white. Both are
 * MSB first and match the bsp_epd framebuffers. */
#define SNAP_MONO_BYTES   (SNAP_PANEL_W / 8 * SNAP_PANEL_H)
#define SNAP_GRAY4_BYTES  (SNAP_PANEL_W / 4 * SNAP_PANEL_H)

#define SNAP_STEPS_MAX    24
#define SNAP_HIST_BINS    1001

/* 8-bit luma, 0 = black. Only 480x720 and 720x480 are accepted. */
typedef struct {
    const uint8_t *luma;
    int width;
    int height;
} snap_image_t;

typedef struct {
    uint8_t steps;      /* 1..SNAP_STEPS_MAX */
    uint8_t band_pct;   /* transition band height, percent of the photo */
    uint8_t grain_pct;  /* 0 = order by darkness only, 100 = grain only */
    uint8_t grain_px;   /* grain cell size, 1 or more */
} snap_develop_params_t;

/* Scratch memory, about 10 KB: keep it off small task stacks. */
typedef struct {
    float rows[2][SNAP_PHOTO_LONG];
    uint32_t hist[SNAP_HIST_BINS];
} snap_work_t;

bool snap_image_valid(const snap_image_t *img);

/* Parse a binary PGM (P5, maxval 255) without copying the pixels. */
bool snap_pgm_parse(const uint8_t *data, size_t len, snap_image_t *out);

/* Turn a camera image upright and centre it on white, giving a photo of
 * 480x720 or 720x480 (square images use the portrait one). `orientation` is
 * the EXIF value; an image that is already upright is not turned again, and
 * mirrored values count as upright. No scaling: false if the image is larger.
 * out holds SNAP_PHOTO_PIXELS bytes and must not overlap src. */
bool snap_fit_photo(const uint8_t *src, int width, int height, int orientation,
                    uint8_t *out, snap_image_t *img);

/* Floyd-Steinberg to `levels` (2 or 4) tones. out holds SNAP_PHOTO_PIXELS
 * values, 0 = black ... levels - 1 = white. */
bool snap_dither(const snap_image_t *img, int levels, uint8_t *out, snap_work_t *work);

/* Fill plan (SNAP_PHOTO_PIXELS) with the step, 1..steps, at which each pixel
 * turns black; 0 means it stays white. A pixel therefore changes at most
 * once, and showing every step yields exactly the two-tone dither. Steps
 * hold nearly equal pixel counts, so none looks idle. */
bool snap_develop_plan(const snap_image_t *img, const snap_develop_params_t *params,
                       uint8_t *plan, snap_work_t *work);

/* Blacken the pixels of one step in a mono frame. Returns how many. */
int snap_develop_step(const snap_image_t *img, const uint8_t *plan, int step, uint8_t *mono);

/* Lay four-tone dither output over a white gray4 frame. */
void snap_render_gray4(const snap_image_t *img, const uint8_t *tones, uint8_t *gray4);

/* Texts for the caption border, drawn by tools/caption_bitmaps.py. */
typedef enum {
    SNAP_CAPTION_NONE,  /* empty border */
    SNAP_CAPTION_FETCHING,
    SNAP_CAPTION_NO_NEW,
    SNAP_CAPTION_NOT_FOUND,
    SNAP_CAPTION_CAMERA_OFF,
    SNAP_CAPTION_FAILED,
    SNAP_CAPTION_LOW_BATTERY,
    SNAP_CAPTION_NOT_PAIRED,
    SNAP_CAPTION_PAIRING,
    SNAP_CAPTION_PAIRED,
    SNAP_CAPTION_PAIR_FAILED,
    SNAP_CAPTION_COUNT,
} snap_caption_t;

/* Fill two mono frames for a refresh that redraws the border only. They are
 * equal over the photo, so its pixels are not driven, and opposite over the
 * border, so what it showed before does not need to be known. */
void snap_caption_frames(snap_caption_t caption, uint8_t *frame, uint8_t *prev);

#ifdef __cplusplus
}
#endif
