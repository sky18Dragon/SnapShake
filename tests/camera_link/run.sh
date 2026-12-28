#!/bin/sh
# Build and run the camera_link host tests.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
components="$root/devices/reterminal-sticky/targets/examples/epd_hello/components"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
c++ -std=c++20 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I "$components/camera_link" -I "$components/camera" -I "$components/geo" \
    "$root/tests/camera_link/test_newest_photo.cpp" -o "$out/test_newest_photo"
"$out/test_newest_photo"

# Use the same ArduinoJson headers as the firmware (installed by IDF).
json="${ARDUINOJSON_DIR:-$components/../managed_components/bblanchon__arduinojson/src}"
c++ -std=c++20 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I "$components/camera_link" -I "$components/snapshake_core/include" -I "$components/geo" -I "$json" \
    "$components/camera_link/photo_info.cpp" "$components/geo/PlaceTable.cpp" \
    "$root/tests/camera_link/test_photo_info.cpp" -o "$out/test_photo_info"
"$out/test_photo_info"

# Exercise the real station lifecycle with deterministic Wi-Fi events.
mkdir -p "$out/freertos"
for header in esp_event esp_log esp_netif esp_timer esp_wifi freertos/FreeRTOS freertos/event_groups freertos/task; do
    echo '#include "wifi_stubs.h"' > "$out/$header.h"
done
c++ -std=c++20 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I "$out" -I "$root/tests/camera_link" -I "$components/camera_link" -I "$components/camera" \
    "$components/camera_link/hotspot.cpp" "$root/tests/camera_link/test_hotspot.cpp" -o "$out/test_hotspot"
"$out/test_hotspot"

c++ -std=c++20 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I "$components/camera_link" -I "$components/camera_link/include" -I "$components/snapshake_core/include" \
    "$root/tests/camera_link/test_recovery.cpp" -o "$out/test_recovery"
"$out/test_recovery"
