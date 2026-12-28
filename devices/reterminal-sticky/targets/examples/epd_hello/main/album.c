#include "album.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LAST_ID 99999999u
#define DIR_NAME "/SNAPSHAK"
#define PATH_BYTES 128

/* Fixed byte layout; never persist structs containing pointers or enum padding.
 * Signature, orientation, aspect, two reserved bytes, sizes, checksum, fields. */
enum { CITY = 20, MODEL = CITY + 32, EXPOSURE = MODEL + 40, HEADER = EXPOSURE + 56 };
_Static_assert(sizeof(((snap_metadata_t *)0)->city) == 32 &&
               sizeof(((snap_metadata_t *)0)->model) == 40 &&
               sizeof(((snap_metadata_t *)0)->exposure) == 56, "version the cache if metadata changes");

static void put32(uint8_t *p, uint32_t n)
{
    for (int i = 0; i < 4; ++i) p[i] = (uint8_t)(n >> (8 * i));
}

static uint32_t get32(const uint8_t *p)
{
    uint32_t n = 0;
    for (int i = 0; i < 4; ++i) n |= (uint32_t)p[i] << (8 * i);
    return n;
}

/* FNV-1a to catch incomplete or damaged cache records. */
static uint32_t tag(const uint8_t *header, const uint8_t *preview, size_t size)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < HEADER; ++i)
        if (i < 16 || i >= 20) h = (h ^ header[i]) * 16777619u;
    for (size_t i = 0; i < size; ++i) h = (h ^ preview[i]) * 16777619u;
    return h;
}

static void path(char *out, const char *root, uint32_t id, const char *ext)
{
    snprintf(out, PATH_BYTES, "%s" DIR_NAME "/%08" PRIu32 ".%s", root, id, ext);
}

/* One scan, bounded memory even on a large card. Orphaned files reserve
 * their number, but only a published cache can appear in history. */
static bool find_id(const char *root, uint32_t from, bool newer, bool allocating, uint32_t *id)
{
    char dir[PATH_BYTES];
    if (strlen(root) + 24 >= PATH_BYTES) return false;
    snprintf(dir, sizeof(dir), "%s" DIR_NAME, root);
    if (allocating && mkdir(dir, 0777) && errno != EEXIST) return false;
    DIR *d = opendir(dir);
    *id = 0;
    if (!d) return !allocating && errno == ENOENT;
    errno = 0;
    struct dirent *entry;
    while ((entry = readdir(d))) {
        const char *n = entry->d_name;
        if (strlen(n) != 12 || n[8] != '.' || (!allocating && strcmp(n + 9, "SNP"))) continue;
        uint32_t value = 0;
        for (int i = 0; i < 8; ++i) {
            if (n[i] < '0' || n[i] > '9') { value = 0; break; }
            value = value * 10 + (n[i] - '0');
        }
        if (!value) continue;
        if (newer ? value > from && (!*id || value < *id) : value < from && value > *id) *id = value;
    }
    const bool ok = errno == 0;
    return closedir(d) == 0 && ok;
}

static bool read_at(int fd, off_t at, uint8_t *p, size_t n)
{
    return lseek(fd, at, SEEK_SET) == at && read(fd, p, n) == (ssize_t)n;
}

/* Inspect outer JPEG segments, skipping embedded EXIF thumbnails. Reject
 * preview-sized responses even when the camera answers HTTP 200. */
static bool original_ok(int fd, uint32_t size)
{
    uint8_t b[9];
    if (size < 16 || !read_at(fd, 0, b, 2) || b[0] != 0xff || b[1] != 0xd8 ||
        !read_at(fd, size - 2, b, 2) || b[0] != 0xff || b[1] != 0xd9) return false;
    for (uint32_t at = 2; at + sizeof(b) < size && at < 1024 * 1024; ) {
        if (!read_at(fd, at, b, sizeof(b)) || b[0] != 0xff) return false;
        if (b[1] == 0xff) { ++at; continue; }
        const uint32_t len = b[2] * 256 + b[3];
        if (len < 2 || at + 2 + len >= size || b[1] == 0xda) return false;
        if (b[1] >= 0xc0 && b[1] <= 0xc2) {
            const int h = b[5] * 256 + b[6], w = b[7] * 256 + b[8];
            return len >= 8 && h && w && (h > 720 || w > 720);
        }
        at += 2 + len;
    }
    return false;
}

bool album_store(const char *root, const camera_link_photo_t *p, camera_cancel_fn cancelled, album_pos_t *saved)
{
    uint32_t id;
    if (!p->jpeg || !p->length || p->length > CAMERA_PREVIEW_MAX || cancelled() ||
        !find_id(root, LAST_ID + 1, false, true, &id) || id >= LAST_ID) return false;
    ++id;
    char tmp[PATH_BYTES], jpg[PATH_BYTES], cache[PATH_BYTES], pending[PATH_BYTES];
    path(tmp, root, id, "TMP");
    path(jpg, root, id, "JPG");
    path(pending, root, id, "NEW");
    path(cache, root, id, "SNP");
    int fd = open(tmp, O_RDWR | O_CREAT | O_EXCL, 0666);
    if (fd < 0) return false;
    const uint32_t bytes = camera_link_original(p->name, fd, cancelled);
    bool ok = bytes && !cancelled() && fsync(fd) == 0 && lseek(fd, 0, SEEK_END) == (off_t)bytes &&
              original_ok(fd, bytes);
    if (close(fd)) ok = false;
    if (!ok) { unlink(tmp); return false; }

    uint8_t header[HEADER] = {'S','N','P','1', (uint8_t)p->metadata.orientation, (uint8_t)p->metadata.aspect};
    put32(header + 8, bytes);
    put32(header + 12, p->length);
    memcpy(header + CITY, p->metadata.city, 32);
    memcpy(header + MODEL, p->metadata.model, 40);
    memcpy(header + EXPOSURE, p->metadata.exposure, 56);
    const uint32_t checksum = tag(header, p->jpeg, p->length);
    put32(header + 16, checksum);
    fd = open(pending, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) { unlink(tmp); return false; }
    ok = write(fd, header, HEADER) == HEADER &&
         write(fd, p->jpeg, p->length) == (ssize_t)p->length && fsync(fd) == 0;
    if (close(fd)) ok = false;
    if (!ok || cancelled() || rename(tmp, jpg)) {
        unlink(tmp);
        unlink(pending);
        return false;
    }
    /* Once published, never delete the original, even if the cache commit fails. */
    if (rename(pending, cache)) { unlink(pending); return false; }
    *saved = (album_pos_t){id, checksum};
    return true;
}

static bool read_record(const char *root, uint32_t id, uint8_t *buffer, camera_link_photo_t *p, uint32_t *checksum)
{
    char file[PATH_BYTES];
    uint8_t h[HEADER];
    struct stat info;
    path(file, root, id, "SNP");
    int fd = open(file, O_RDONLY);
    if (fd < 0) return false;
    bool ok = read(fd, h, HEADER) == HEADER && !memcmp(h, "SNP1", 4);
    const size_t length = ok ? get32(h + 12) : 0;
    ok = ok && length && length <= CAMERA_PREVIEW_MAX && h[5] <= SNAP_ASPECT_16_9 &&
         (h[4] == 1 || h[4] == 3 || h[4] == 6 || h[4] == 8) &&
         !h[MODEL-1] && !h[EXPOSURE-1] && !h[HEADER-1] &&
         read(fd, buffer, length) == (ssize_t)length && tag(h, buffer, length) == get32(h + 16);
    if (close(fd) || !ok) return false;
    path(file, root, id, "JPG");
    if (stat(file, &info) || !S_ISREG(info.st_mode) || info.st_size != (off_t)get32(h + 8)) return false;
    *p = (camera_link_photo_t){.jpeg = buffer, .length = length};
    p->metadata.orientation = h[4];
    p->metadata.aspect = (snap_aspect_t)h[5];
    memcpy(p->metadata.city, h + CITY, 32);
    memcpy(p->metadata.model, h + MODEL, 40);
    memcpy(p->metadata.exposure, h + EXPOSURE, 56);
    *checksum = get32(h + 16);
    return true;
}

album_result_t album_step(const char *root, album_pos_t from, bool newer, uint8_t *buffer,
                          camera_link_photo_t *photo, album_pos_t *selected)
{
    if (!buffer || strlen(root) + 24 >= PATH_BYTES) return ALBUM_ERROR;
    /* Different card, missing cursor, or a print made without a card: enter
     * at the newest complete record, whichever side key was pressed. */
    uint32_t check;
    if (!from.id || !read_record(root, from.id, buffer, photo, &check) || check != from.tag) {
        newer = false;
        from.id = LAST_ID + 1;
    }
    bool skipped = false;
    for (;;) {
        uint32_t id;
        if (!find_id(root, from.id, newer, false, &id)) return ALBUM_ERROR;
        if (!id) return skipped ? ALBUM_ERROR : ALBUM_END;
        if (read_record(root, id, buffer, photo, &check)) {
            *selected = (album_pos_t){id, check};
            return ALBUM_OK;
        }
        skipped = true;
        from.id = id;
    }
}
