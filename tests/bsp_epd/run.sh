#!/bin/sh
# Build bsp_epd.c against host stubs and run every scenario.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
bsp="$root/devices/reterminal-sticky/targets/bsp"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
mkdir -p "$out/driver" "$out/freertos"
for header in esp_err.h esp_heap_caps.h esp_log.h esp_timer.h driver/gpio.h driver/spi_master.h \
    freertos/FreeRTOS.h freertos/task.h; do
    echo '#include "stubs.h"' > "$out/$header"
done
cc -std=c11 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I "$out" -I "$root/tests/bsp_epd" -I "$bsp/include" \
    "$bsp/src/bsp_epd.c" "$root/tests/bsp_epd/test_epd.c" -o "$out/test_epd"
for scenario in play forgotten_end changed timeout deaf ssd2677_id ssd2677_busy; do
    "$out/test_epd" "$scenario"
done
