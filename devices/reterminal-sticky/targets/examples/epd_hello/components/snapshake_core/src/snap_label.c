#include "snapshake_core.h"

#include <string.h>

typedef struct {
    uint32_t key, offset;
    uint8_t width, height;
    int8_t top;
    uint8_t advance;
} glyph_t;

#include "print_data.h"

enum { NOTICE_WIDTH = 184, NOTICE_HEIGHT = 24, PROMPT_FONT = 40 };

static const glyph_t *lookup(int size, unsigned code)
{
    const unsigned key = ((unsigned)size << 16) | code;
    size_t lo = 0, hi = sizeof(glyphs) / sizeof(glyphs[0]);
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (glyphs[mid].key == key) return &glyphs[mid];
        if (glyphs[mid].key < key) lo = mid + 1;
        else hi = mid;
    }
    return NULL;
}

static bool dot(const glyph_t *g, int x, int y)
{
    if (!g || x < 0 || y < 0 || x >= g->width || y >= g->height) return false;
    return ink[g->offset + y * ((g->width + 7) / 8) + x / 8] & (0x80 >> (x & 7));
}

/* The table supplies CJK characters. Camera and exposure fields are ASCII. */
static const glyph_t *next(const char **text, int size)
{
    const unsigned char *s = (const unsigned char *)*text;
    unsigned code = *s++;
    if ((code & 0xf0) == 0xe0 && (s[0] & 0xc0) == 0x80 && (s[1] & 0xc0) == 0x80) {
        code = ((code & 15) << 12) | ((s[0] & 63) << 6) | (s[1] & 63);
        s += 2;
    }
    *text = (const char *)s;
    return lookup(size, code);
}

static int pixel(bool wide, int x, int y)
{
    return wide ? x * SNAP_PANEL_W + SNAP_PANEL_W - 1 - y : y * SNAP_PANEL_W + x;
}

static void line(uint8_t *gray4, bool wide, const char *text, int size, int left, int top, int space)
{
    int width = 0;
    const char *p = text;
    while (*p) {
        const glyph_t *g = next(&p, size);
        if (g) width += g->advance;
    }
    if (!width || space <= 0) return;
    const int scaled = width < space ? width : space;
    int pen = 0;
    while (*text) {
        const glyph_t *g = next(&text, size);
        if (!g) continue;
        for (int y = 0; y < g->height; ++y) {
            const int row = top + g->top + y;
            if (row < 0 || row >= (wide ? SNAP_PANEL_W : SNAP_PANEL_H)) continue;
            for (int x = 0; x < g->width; ++x) {
                if (!dot(g, x, y)) continue;
                const int col = (pen + x) * scaled / width;
                if (col >= space) continue;
                const int i = pixel(wide, left + col, row);
                gray4[i / 4] &= (uint8_t)~(3 << (6 - 2 * (i & 3)));
            }
        }
        pen += g->advance;
    }
}

void snap_render_label(const snap_image_t *img, const snap_metadata_t *meta, uint8_t *gray4)
{
    const snap_notice_t area = snap_notice_area(img, meta);
    const bool wide = area.wide;
    const char *fields[] = {meta->city, meta->model, meta->exposure};
    int y = area.y;
    for (int i = 0; i < 3; ++i) {
        if (!fields[i][0]) continue;
        const bool title = y == area.y && i != 2;
        const int size = title ? (wide ? 26 : 32) : (wide ? 20 : 22);
        const int limit = y == area.y ? area.right - NOTICE_WIDTH - 8 - img->x : img->width;
        line(gray4, wide, fields[i], size, img->x, y, limit < img->width ? limit : img->width);
        y += (title ? (wide ? 28 : 34) : (wide ? 20 : 24)) + (wide ? 6 : 10);
    }
}

static bool battery(int x, int y)
{
    if (x >= 37) return y >= 6 && y < 14;
    return x >= 0 && x < 36 && y >= 0 && y < 20 &&
           (x < 3 || x >= 33 || y < 3 || y >= 17 || (x >= 5 && x < 9 && y >= 5 && y < 15));
}

static bool valid_notice(snap_notice_t area)
{
    return area.version == 1 && area.wide <= 1 && area.right >= NOTICE_WIDTH &&
           area.right <= (area.wide ? SNAP_PANEL_H : SNAP_PANEL_W) &&
           area.y + NOTICE_HEIGHT <= (area.wide ? SNAP_PANEL_W : SNAP_PANEL_H);
}

/* Measure from the last pixel of the visible print, even after rotation.
 * On a very long caption, drop the text and fit the symbol into the
 * guaranteed 24 px outer margin. Never move the icon or cover a label. */
void snap_render_battery(snap_notice_t area, uint8_t *gray4)
{
    if (!gray4 || !valid_notice(area)) return;
    const glyph_t *g = lookup(PROMPT_FONT, SNAP_CAPTION_BATTERY_ICON); /* 请充电 */
    const int right = (area.wide ? SNAP_PANEL_H : SNAP_PANEL_W) - 1;
    const int bottom_margin = 10;
    const int bottom = (area.wide ? SNAP_PANEL_W : SNAP_PANEL_H) - 1 - bottom_margin;
    const int width = g ? 40 + 10 + g->width : 40;
    bool compact = false;
    for (int y = 0; y < NOTICE_HEIGHT && !compact; ++y) {
        for (int x = 0; x < width + 4; ++x) {
            const int i = pixel(area.wide, right - x, bottom - y);
            if (((gray4[i / 4] >> (6 - 2 * (i & 3))) & 3) != 3) {
                compact = true;
                break;
            }
        }
    }
    for (int y = 0; y < NOTICE_HEIGHT; ++y) {
        for (int x = 0; x < (compact ? 20 : width); ++x) {
            const bool symbol = compact ? battery(2 * x, y * 3 / 2) : x < 40 && battery(x, y);
            if (!symbol && (compact || !g || !dot(g, width - 1 - x, g->height - 1 - y))) continue;
            const int i = pixel(area.wide, right - x, bottom - y);
            gray4[i / 4] &= (uint8_t)~(3 << (6 - 2 * (i & 3)));
        }
    }
}

/* Differential mono refresh. Outside this rectangle the two buffers must
 * agree, even when the panel still holds a four-tone image from before sleep. */
void snap_notice_frames(snap_notice_t area, snap_caption_t caption, uint8_t *frame, uint8_t *prev)
{
    if (!area.version) {
        snap_caption_frames(caption, frame, prev);  /* pre-upgrade print */
        return;
    }
    memset(frame, 0xff, SNAP_MONO_BYTES);
    memset(prev, 0xff, SNAP_MONO_BYTES);
    if (!valid_notice(area)) return;
    const glyph_t *g = lookup(PROMPT_FONT, caption);
    for (int y = 0; y < NOTICE_HEIGHT; ++y) {
        for (int x = 0; x < NOTICE_WIDTH; ++x) {
            const int end = x - NOTICE_WIDTH;
            const int i = pixel(area.wide, area.right + end, area.y + y);
            const bool black = caption == SNAP_CAPTION_BATTERY_ICON ? battery(end + 40, y - 2) :
                               g && dot(g, end + g->width, y - (NOTICE_HEIGHT - g->height) / 2);
            (black ? frame : prev)[i / 8] &= (uint8_t)~(0x80 >> (i & 7));
        }
    }
}
