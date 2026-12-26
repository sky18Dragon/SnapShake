/*
 * One RICOH GR IV: pair it over Bluetooth and fetch its newest photo over its
 * own hotspot. Blocking; call everything from one task, after NVS is ready.
 *
 * The hotspot is switched off before camera_link_fetch() returns, whatever the
 * result. Its name and passphrase stay in RAM and are never logged.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CAMERA_LINK_NAME_BYTES 64

typedef enum {
    CAMERA_LINK_OK,
    CAMERA_LINK_NO_NEW,      /* the newest photo is the known one */
    CAMERA_LINK_NOT_PAIRED,
    CAMERA_LINK_NOT_FOUND,   /* out of range, Bluetooth off or in use */
    CAMERA_LINK_OFF,         /* reached, but the camera is switched off */
    CAMERA_LINK_FAILED,      /* hotspot or download */
} camera_link_result_t;

typedef struct {
    char name[CAMERA_LINK_NAME_BYTES];  /* folder/file */
    const uint8_t *jpeg;                /* valid until the next fetch */
    size_t length;
    int orientation;                    /* EXIF value from the camera, 1 if unknown */
} camera_link_photo_t;

const char *camera_link_result_name(camera_link_result_t result);

bool camera_link_paired(void);

/* Pair the nearest GR IV and remember it. The camera must be on, with
 * Bluetooth enabled; confirm the request on its screen. About 5 s to scan and
 * up to 16 s to pair. */
camera_link_result_t camera_link_pair(void);

/* Fetch the newest JPEG as a 720x480 preview unless its name is `known`.
 * Gives up after about 30 s, plus the time to switch the hotspot off. Keeps
 * the Bluetooth link, so the next fetch is faster. */
camera_link_result_t camera_link_fetch(const char *known, camera_link_photo_t *out);

/* Drop the link and stop the radio. Call before deep sleep. */
void camera_link_stop(void);

#ifdef __cplusplus
}
#endif
