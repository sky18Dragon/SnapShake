#!/bin/sh
# Drive the real controller with scripted debounced levels, clock and camera.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
target="$root/devices/reterminal-sticky/targets"
app="$target/examples/epd_hello"
core="$app/components/snapshake_core"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
mkdir -p "$out/freertos"
for h in esp_heap_caps esp_err esp_log esp_attr esp_check esp_timer nvs codecraft_config freertos/FreeRTOS freertos/task; do
    echo '#include "stubs.h"' > "$out/$h.h"
done
cc -std=c11 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I "$out" -I "$root/tests/interaction" -I "$target/bsp/include" -I "$app/main" \
    -I "$app/components/camera_link/include" -I "$core/include" \
    "$app/main/main.c" "$core/src/snap_motion.c" "$root/tests/interaction/test.c" -lm -o "$out/controller"
for scenario in status_ready status_locked short_status status_pause pause_top slow early slow_cancel off_unconfirmed \
                guide pair cancel timeout offline download retry shake_lock low swap abort expire swap_retry swap_cancel \
                interrupted invalid jpeg guard swap_legacy duplicate motion legacy decode_error first_repeat first_error \
                first_off first_missing first_invalid pair_missing pair_reject pair_save cancel_wait first_cancel \
                cancel_late cancel_decode cancel_retry charging recharge combo_abort busy_key locked_key \
                previous next page_pair page_end busy_down page_bad no_card write_fail retry_save history_top \
                history_offline page_held down_chord upgrade warn_print low_missing low_corrupt first_low \
                timer_warn timer_charge timer_same timer_locked timer_hold timer_clear timer_error timer_normal; do
    "$out/controller" "$scenario"
done
