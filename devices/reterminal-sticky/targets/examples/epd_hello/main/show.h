/* Puts photos and captions on the panel. Call from one task only: refreshes
 * that can run in the background use a worker task inside, and every function
 * waits for the previous refresh first. */
#pragma once

#include "esp_err.h"
#include "snapshake_core.h"

/* Clear to white, then develop bottom-up in black and white (about 8 s).
 * A photo that cannot be shown is refused before the old one is cleared. */
esp_err_t show_develop(const snap_image_t *photo, const snap_metadata_t *meta);

/* Replace the developed photo with its 4-level grey version; it flashes. */
esp_err_t show_fix(const snap_notice_t *battery);

/* First-use screens share a common illustration. No previous print may exist. */
void show_intro(snap_caption_t status);

/* Start updating the current print’s notice area and return at once. The photo stays. */
void show_caption(snap_caption_t caption, snap_notice_t area);

/* Wait for the last refresh. Call before cutting the panel power. */
void show_wait(void);

/* Offline page turn, without the new-photo development animation. */
esp_err_t show_history(const snap_image_t *photo, const snap_metadata_t *meta, bool battery);
