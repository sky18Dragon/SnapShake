/*
 * SnapShake input core: shake recognition, rest detection, the limit on false
 * wake-ups and short or long key presses. Plain C, no ESP-IDF, no heap. Accelerations are in g and
 * include gravity; times are milliseconds from any fixed start.
 *
 * All thresholds are starting values until they are tuned on real shakes and
 * walks. See docs/需求计划.md (R2, R4, R11).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { float x, y, z; } snap_accel_t;

/* Sample at least every 20 ms with a range of 8 g or more. */
/* Five turns span two whole periods, so an uneven walking rhythm cannot look
 * faster than it is. 800 ms puts the limit at 2.5 Hz: walking is about 2 Hz,
 * shaking 3 Hz or more. */
#define SNAP_SHAKE_SWINGS      5
#define SNAP_SHAKE_SWING_G     1.5f  /* smallest change between two turns */
#define SNAP_SHAKE_WINDOW_MS   800
#define SNAP_SHAKE_MIN_GAP_MS  50    /* closer turns are vibration */
/* After a wake-up watch this long, and on while swings keep coming. */
#define SNAP_SHAKE_CONFIRM_MS  1200
#define SNAP_SHAKE_PAUSE_MS    600
#define SNAP_SHAKE_WATCH_MS    3000

/* Counts large back-and-forth swings between turning points. Only differences
 * matter, so orientation and starting in mid-shake do not. */
typedef struct {
    snap_accel_t turn;       /* furthest point in the current direction */
    snap_accel_t furthest;   /* from the start, used until the first swing */
    snap_accel_t direction;  /* unit vector, zero until the first swing */
    uint32_t swing_ms[SNAP_SHAKE_SWINGS];
    uint8_t swings;          /* swings in the window, for logs */
    float largest_g;         /* largest swing so far, for logs */
    bool started;
} snap_shake_t;

/* Zero-initialise the state. Returns true once enough swings line up. */
bool snap_shake_update(snap_shake_t *s, snap_accel_t a, uint32_t now_ms);

/* False when it is time to give up on a wake-up that began at start_ms. */
bool snap_shake_worth_watching(const snap_shake_t *s, uint32_t start_ms, uint32_t now_ms);

#define SNAP_REST_G   0.08f
#define SNAP_REST_MS  1000

typedef struct {
    snap_accel_t anchor;
    uint32_t since_ms;
    bool started;
} snap_rest_t;

/* Returns true after the device has kept still for SNAP_REST_MS. */
bool snap_rest_update(snap_rest_t *r, snap_accel_t a, uint32_t now_ms);

#define SNAP_FALSE_WAKES        5
#define SNAP_FALSE_WAKE_SPAN_S  600
#define SNAP_WAKE_PAUSE_S       600

typedef struct {
    uint32_t first_s;
    uint8_t count;
} snap_wake_guard_t;

/* Report a wake-up that was not a shake. Returns true when shake wake-up
 * should pause for SNAP_WAKE_PAUSE_S. */
bool snap_wake_guard_false(snap_wake_guard_t *g, uint32_t now_s);

typedef enum { SNAP_PRESS_NONE, SNAP_PRESS_SHORT, SNAP_PRESS_LONG } snap_press_event_t;

typedef struct {
    uint32_t since_ms;
    bool down;
    bool reported;  /* long press already reported, ignore the release */
} snap_press_t;

/* Reports a short press on release and a long press once held for long_ms. */
snap_press_event_t snap_press_update(snap_press_t *p, bool pressed, uint32_t now_ms, uint32_t long_ms);

/* Down + top owns both keys until release, even if aborted early. */
typedef enum { SNAP_KEY_NONE, SNAP_KEY_TOP, SNAP_KEY_LOCK, SNAP_KEY_SWAP } snap_key_action_t;
typedef struct {
    snap_press_t top, combo;
    bool consumed;
} snap_keys_t;

snap_key_action_t snap_keys_update(snap_keys_t *keys, bool top, bool down, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
