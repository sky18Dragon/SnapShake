/*
 * One RICOH GR IV: pair it over Bluetooth and fetch its newest photo over its
 * own hotspot. Blocking; call everything from one task, after NVS is ready.
 *
 * The hotspot is switched off before camera_link_fetch() returns, whatever the
 * result. Its name and passphrase stay in RAM and are never logged.
 */
#pragma once

#include "snapshake_core.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CAMERA_LINK_NAME_BYTES 64
#define CAMERA_PREVIEW_MAX (256u * 1024u)

typedef enum {
    CAMERA_LINK_OK,
    CAMERA_LINK_NO_NEW,      /* the newest photo is the known one */
    CAMERA_LINK_NOT_PAIRED,
    CAMERA_LINK_NOT_FOUND,   /* out of range, Bluetooth off or in use */
    CAMERA_LINK_OFF,         /* reached, but the camera is switched off */
    CAMERA_LINK_FAILED,      /* hotspot or download */
    CAMERA_LINK_NO_JPEG,
    CAMERA_LINK_BOND_REJECTED,
    CAMERA_LINK_CANCELLED,
    CAMERA_LINK_PAIR_TIMEOUT,
    CAMERA_LINK_SAVE_FAILED,
} camera_link_result_t;

typedef enum {
    CAMERA_PROGRESS_CONFIRM, CAMERA_PROGRESS_WAIT, CAMERA_PROGRESS_DOWNLOAD
} camera_progress_t;

/* Synchronous callbacks on the caller's task. Cancel is latched by the key
 * task and checked between blocking driver calls, before saving a pairing. */
typedef void (*camera_progress_fn)(camera_progress_t);
typedef bool (*camera_cancel_fn)(void);

typedef struct {
    char name[CAMERA_LINK_NAME_BYTES];  /* folder/file */
    const uint8_t *jpeg;                /* valid until the next fetch */
    size_t length;
    snap_metadata_t metadata;
} camera_link_photo_t;

/* Called synchronously with the hotspot still up. Only this callback may
 * stream the corresponding original. Returns bytes written, or 0 on error. */
typedef void (*camera_archive_fn)(const camera_link_photo_t *photo, camera_cancel_fn cancelled);
uint32_t camera_link_original(const char *name, int fd, camera_cancel_fn cancelled);

const char *camera_link_result_name(camera_link_result_t result);

bool camera_link_paired(void);

/* Pair the nearest GR IV and remember it. The camera must be on, with
 * Bluetooth enabled; confirm the request on its screen. About 5 s to scan and
 * up to 16 s to pair. */
camera_link_result_t camera_link_pair(camera_progress_fn progress, camera_cancel_fn cancelled);

/* Fetch the newest JPEG as a 720x480 preview unless its name is `known`.
 * retry_known allows backup of an unchanged file only after the normal
 * wait for a newer photo on a slow camera card.
 * Gives up after about 30 s, plus the time to switch the hotspot off. Keeps
 * the Bluetooth link, so the next fetch is faster. The optional archive
 * callback has its own time budget. Check cancellation between
 * blocking requests, always closing the hotspot before returning. */
camera_link_result_t camera_link_fetch(const char *known, camera_link_photo_t *out,
                                       camera_progress_fn progress, camera_cancel_fn cancelled,
                                       camera_archive_fn archive, bool retry_known);

/* Drop the link and stop the radio. Call before deep sleep. */
void camera_link_stop(void);

#ifdef __cplusplus
}
#endif
