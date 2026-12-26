#pragma once

#include "snapshake_core.h"

#define SNAP_CAPTION_BITMAP_H 40

/* 1 bpp, MSB first, 1 = ink. The width is a multiple of 8. */
typedef struct {
    const uint8_t *data;
    int width;
} snap_caption_bitmap_t;

/* Indexed by snap_caption_t; SNAP_CAPTION_NONE has no data. */
extern const snap_caption_bitmap_t SNAP_CAPTION_BITMAPS[SNAP_CAPTION_COUNT];
