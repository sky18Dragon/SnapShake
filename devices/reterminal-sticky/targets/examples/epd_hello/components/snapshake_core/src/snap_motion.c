#include "snap_motion.h"

#include <math.h>

static snap_accel_t minus(snap_accel_t a, snap_accel_t b)
{
    return (snap_accel_t){a.x - b.x, a.y - b.y, a.z - b.z};
}

static float dot(snap_accel_t a, snap_accel_t b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static bool window_full(const snap_shake_t *s, uint32_t now_ms)
{
    return s->swings == SNAP_SHAKE_SWINGS && now_ms - s->swing_ms[0] <= SNAP_SHAKE_WINDOW_MS;
}

static void record_swing(snap_shake_t *s, uint32_t now_ms)
{
    int kept = 0;
    for (int i = 0; i < s->swings; i++) {
        const bool recent = now_ms - s->swing_ms[i] <= SNAP_SHAKE_WINDOW_MS;
        const bool room = s->swings - i < SNAP_SHAKE_SWINGS;
        if (recent && room) s->swing_ms[kept++] = s->swing_ms[i];
    }
    s->swing_ms[kept++] = now_ms;
    s->swings = (uint8_t)kept;
}

/* Sampling can begin halfway through a swing, where no point is a full swing
 * away from the start. Measure from the furthest point seen instead. */
static void track_first_turn(snap_shake_t *s, snap_accel_t a)
{
    const snap_accel_t reach = minus(s->furthest, s->turn);
    const snap_accel_t now = minus(a, s->turn);
    const snap_accel_t back = minus(a, s->furthest);
    if (dot(now, now) > dot(reach, reach)) s->furthest = a;
    if (dot(back, back) >= SNAP_SHAKE_SWING_G * SNAP_SHAKE_SWING_G) s->turn = s->furthest;
}

bool snap_shake_update(snap_shake_t *s, snap_accel_t a, uint32_t now_ms)
{
    if (!s->started) {
        s->started = true;
        s->turn = s->furthest = a;
        return false;
    }
    const bool first = dot(s->direction, s->direction) == 0.0f;
    if (first) track_first_turn(s, a);
    const snap_accel_t move = minus(a, s->turn);
    const float along = dot(move, s->direction);
    if (along > 0.0f) {  /* still heading the same way */
        s->turn = a;
        return false;
    }
    const float size = first ? sqrtf(dot(move, move)) : -along;
    if (size < SNAP_SHAKE_SWING_G) return false;

    const float length = sqrtf(dot(move, move));
    s->direction = (snap_accel_t){move.x / length, move.y / length, move.z / length};
    s->turn = a;
    if (size > s->largest_g) s->largest_g = size;
    if (s->swings && now_ms - s->swing_ms[s->swings - 1] < SNAP_SHAKE_MIN_GAP_MS) {
        s->swings = 0;  /* vibration: start over */
    }
    record_swing(s, now_ms);
    return window_full(s, now_ms);
}

bool snap_shake_worth_watching(const snap_shake_t *s, uint32_t start_ms, uint32_t now_ms)
{
    const uint32_t watched = now_ms - start_ms;
    if (watched < SNAP_SHAKE_CONFIRM_MS) return true;
    if (watched >= SNAP_SHAKE_WATCH_MS || s->swings == 0) return false;
    return now_ms - s->swing_ms[s->swings - 1] < SNAP_SHAKE_PAUSE_MS;
}

bool snap_rest_update(snap_rest_t *r, snap_accel_t a, uint32_t now_ms)
{
    const snap_accel_t move = minus(a, r->anchor);
    if (!r->started || dot(move, move) > SNAP_REST_G * SNAP_REST_G) {
        *r = (snap_rest_t){.anchor = a, .since_ms = now_ms, .started = true};
        return false;
    }
    return now_ms - r->since_ms >= SNAP_REST_MS;
}

bool snap_wake_guard_false(snap_wake_guard_t *g, uint32_t now_s)
{
    if (g->count == 0 || now_s - g->first_s > SNAP_FALSE_WAKE_SPAN_S) {
        *g = (snap_wake_guard_t){.first_s = now_s};
    }
    if (++g->count < SNAP_FALSE_WAKES) return false;
    g->count = 0;
    return true;
}

snap_press_event_t snap_press_update(snap_press_t *p, bool pressed, uint32_t now_ms, uint32_t long_ms)
{
    if (pressed && !p->down) {
        *p = (snap_press_t){.since_ms = now_ms, .down = true};
    } else if (pressed && !p->reported && now_ms - p->since_ms >= long_ms) {
        p->reported = true;
        return SNAP_PRESS_LONG;
    } else if (!pressed && p->down) {
        p->down = false;
        if (!p->reported) return SNAP_PRESS_SHORT;
    }
    return SNAP_PRESS_NONE;
}

snap_key_action_t snap_keys_update(snap_keys_t *k, bool top, bool down, uint32_t now_ms)
{
    if (k->consumed) {
        if (!top && !down) *k = (snap_keys_t){0};
        return SNAP_KEY_NONE;
    }
    if (k->combo.down || (down && (top || k->top.down))) {
        if (!down || !top) {
            k->consumed = true;
        } else if (snap_press_update(&k->combo, true, now_ms, 3000) == SNAP_PRESS_LONG) {
            k->consumed = true;
            return SNAP_KEY_SWAP;
        }
        return SNAP_KEY_NONE;
    }
    const snap_press_event_t action = snap_press_update(&k->top, top, now_ms, 2000);
    if (action == SNAP_PRESS_LONG) {
        k->consumed = true;
        return SNAP_KEY_LOCK;
    }
    return action == SNAP_PRESS_SHORT ? SNAP_KEY_TOP : SNAP_KEY_NONE;
}
