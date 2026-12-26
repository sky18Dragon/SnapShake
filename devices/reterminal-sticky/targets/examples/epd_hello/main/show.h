/* Puts photos and captions on the panel. Call from one task only: refreshes
 * that can run in the background use a worker task inside, and every function
 * waits for the previous refresh first. */
#pragma once

#include "esp_err.h"
#include "snapshake_core.h"

/* Clear to white, then develop bottom-up in black and white (about 8 s).
 * A photo that cannot be shown is refused before the old one is cleared. */
esp_err_t show_develop(const snap_image_t *photo);

/* Replace the developed photo with its 4-level grey version; it flashes. */
esp_err_t show_fix(void);

/* Start redrawing the caption border and return at once. The photo stays. */
void show_caption(snap_caption_t caption);

/* Wait for the last refresh. Call before cutting the panel power. */
void show_wait(void);
