#pragma once

#include "camera_link.h"

typedef struct { uint32_t id, tag; } album_pos_t;
typedef enum { ALBUM_OK, ALBUM_END, ALBUM_ERROR } album_result_t;

/* Mounted card only. No file handles survive these calls. The .JPG is the
 * untouched camera original. The .SNP sidecar is the offline print cache. */
bool album_store(const char *root, const camera_link_photo_t *photo, camera_cancel_fn cancelled,
                 album_pos_t *saved);
album_result_t album_step(const char *root, album_pos_t from, bool newer, uint8_t *buffer,
                          camera_link_photo_t *photo, album_pos_t *selected);
