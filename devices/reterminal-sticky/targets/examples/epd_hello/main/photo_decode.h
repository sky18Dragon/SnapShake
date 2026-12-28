/* JPEG preview from the camera to an upright photo. Single task only. */
#pragma once

#include "esp_err.h"
#include "snapshake_core.h"

/* `out` points into a buffer that the next call overwrites. */
esp_err_t photo_decode(const uint8_t *jpeg, size_t length, const snap_metadata_t *meta, snap_image_t *out);
