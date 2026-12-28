#include "snapshake_core.h"

/* One whitespace-separated header number; stops on the byte after it. */
static bool read_number(const uint8_t *data, size_t len, size_t *pos, int *out)
{
    while (*pos < len && (data[*pos] == ' ' || data[*pos] == '\n')) (*pos)++;
    const size_t start = *pos;
    int value = 0;
    while (*pos < len && data[*pos] >= '0' && data[*pos] <= '9') {
        if (value > 9999) return false;
        value = value * 10 + (data[(*pos)++] - '0');
    }
    *out = value;
    return *pos > start;
}

bool snap_pgm_parse(const uint8_t *data, size_t len, snap_image_t *out)
{
    size_t pos = 2;
    int width, height, maxval;
    if (!data || !out || len < 3 || data[0] != 'P' || data[1] != '5') return false;
    if (!read_number(data, len, &pos, &width) || !read_number(data, len, &pos, &height) ||
        !read_number(data, len, &pos, &maxval) || maxval != 255 || pos >= len) {
        return false;
    }
    pos++;  /* exactly one whitespace byte precedes the pixels */
    const snap_image_t img = {.luma = data + pos, .width = width, .height = height};
    if (!snap_image_valid(&img) || len - pos < (size_t)width * height) return false;
    *out = img;
    return true;
}
