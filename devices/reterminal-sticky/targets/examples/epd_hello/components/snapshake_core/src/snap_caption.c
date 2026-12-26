#include <string.h>

#include "snap_caption_data.h"

#define ROW_BYTES (SNAP_PANEL_W / 8)
#define MARGIN_X  24
#define TEXT_Y    (SNAP_PHOTO_LONG + (SNAP_PANEL_H - SNAP_PHOTO_LONG - SNAP_CAPTION_BITMAP_H) / 2)

void snap_caption_frames(snap_caption_t caption, uint8_t *frame, uint8_t *prev)
{
    memset(frame, 0xFF, SNAP_MONO_BYTES);
    if (caption > SNAP_CAPTION_NONE && caption < SNAP_CAPTION_COUNT) {
        const snap_caption_bitmap_t *text = &SNAP_CAPTION_BITMAPS[caption];
        const int bytes = text->width / 8;
        for (int y = 0; y < SNAP_CAPTION_BITMAP_H; y++) {
            uint8_t *row = frame + (TEXT_Y + y) * ROW_BYTES + MARGIN_X / 8;
            for (int i = 0; i < bytes; i++) row[i] = (uint8_t)~text->data[y * bytes + i];
        }
    }
    memcpy(prev, frame, SNAP_MONO_BYTES);
    for (int i = SNAP_PHOTO_LONG * ROW_BYTES; i < SNAP_MONO_BYTES; i++) prev[i] = (uint8_t)~frame[i];
}
