/* Puts a photo on the panel like an instant print. Single task only. */
#pragma once

#include "esp_err.h"
#include "snapshake_core.h"

/* Clear to white, then develop bottom-up in black and white (about 10 s).
 * The old photo stays until the new one is prepared. */
esp_err_t show_develop(const snap_image_t *photo);

/* Replace the developed photo with its 4-level grey version; it flashes. */
esp_err_t show_fix(void);
