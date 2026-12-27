#include "snapshake_core.h"

#include <string.h>

typedef struct {
    uint32_t offset;
    uint16_t w, h;
} sprite_t;

#include "intro_data.h"

static void pixel(uint8_t *frame, int x, int y, bool black)
{
    int i = y * SNAP_PANEL_W + x;
    uint8_t bit = 0x80 >> (i & 7);
    if (black) frame[i / 8] &= (uint8_t)~bit;
    else frame[i / 8] |= bit;
}

static void draw(uint8_t *frame, sprite_t s, int cx, int cy)
{
    const int left = cx - s.w / 2, top = cy - s.h / 2;
    if (left < 0 || left + s.w > SNAP_PANEL_W || top < 0 || top + s.h > SNAP_PANEL_H) return;
    for (int y = 0; y < s.h; ++y) {
        const uint8_t *row = bitmap + s.offset + y * ((s.w + 7) / 8);
        for (int x = 0; x < s.w; ++x)
            if (row[x / 8] & (0x80 >> (x & 7))) pixel(frame, left + x, top + y, true);
    }
}

static void badge(uint8_t *frame, bool ok, bool busy)
{
    for (int y = -41; y <= 41; ++y) {
        for (int x = -41; x <= 41; ++x) {
            int d = x * x + y * y;
            if (d > 41 * 41) continue;
            bool mark;
            if (ok) {
                int edge = x < -6 ? x + 18 : 6 - x;
                mark = x >= -21 && x <= 21 && y >= edge - 5 && y <= edge + 5;
            } else if (busy) {
                int dx = x < -7 ? x + 15 : x > 7 ? x - 15 : x;
                mark = dx * dx + y * y <= 20;
            } else {
                mark = x >= -3 && x <= 3 && y >= -17 && y <= 6;
                mark |= x * x + (y - 15) * (y - 15) <= 18;
            }
            pixel(frame, 405 + x, 397 + y, d <= 35 * 35 && !mark);
        }
    }
}

void snap_intro_frame(snap_caption_t status, uint8_t *frame)
{
    if ((unsigned)status >= SNAP_CAPTION_COUNT) status = SNAP_CAPTION_NONE;
    const bool start = status == SNAP_CAPTION_NONE;
    const bool ok = status == SNAP_CAPTION_PAIRED || status == SNAP_CAPTION_CHANGED ||
                    status == SNAP_CAPTION_KEPT || status == SNAP_CAPTION_UNLOCKED;
    const bool busy = status == SNAP_CAPTION_SEARCH || status == SNAP_CAPTION_PAIRING ||
                      status == SNAP_CAPTION_CONNECTING || status == SNAP_CAPTION_FETCHING ||
                      status == SNAP_CAPTION_WAITING || status == SNAP_CAPTION_SWAP ||
                      status == SNAP_CAPTION_SWAP_SEARCH || status == SNAP_CAPTION_SWAP_CONFIRM;
    memset(frame, 0xff, SNAP_MONO_BYTES);
    draw(frame, common[0], 240, 76);
    draw(frame, common[start ? 1 : ok ? 3 : 2], 240, 132);
    draw(frame, common[4], 240, 305);
    for (int x = 54; x < 426; ++x) {
        pixel(frame, x, 681, true);
        pixel(frame, x, 682, true);
    }
    if (start) {
        for (int n = 0; n < 3; ++n) {
            const int cy = 483 + n * 67;
            for (int y = -19; y <= 19; ++y)
                for (int x = -19; x <= 19; ++x) {
                    const int d = x * x + y * y;
                    if (d >= 16 * 16 && d <= 19 * 19) pixel(frame, 74 + x, cy + y, true);
                }
            draw(frame, common[9 + n], 74, cy);
            draw(frame, common[6 + n], 112 + common[6 + n].w / 2, cy);
        }
        draw(frame, common[5], 240, 733);
    } else {
        badge(frame, ok, busy);
        draw(frame, pages[status][0], 240, 503);
        draw(frame, pages[status][1], 240, 571);
        draw(frame, pages[status][2], 240, 733);
    }
}
