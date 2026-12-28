#!/bin/sh
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
app="$root/devices/reterminal-sticky/targets/examples/epd_hello"
c="$app/components"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
mkdir "$out/tf"
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g \
  -I"$c/snapshake_core/include" -I"$c/camera_link/include" -I"$app/main" \
  -c "$app/main/album.c" -o "$out/album.o"
echo '#include "http_stubs.h"' >"$out/esp_http_client.h"
echo '#include "http_stubs.h"' >"$out/esp_timer.h"
json="${ARDUINOJSON_DIR:-$app/managed_components/bblanchon__arduinojson/src}"
c++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined -g \
  -I"$out" -I"$root/tests/album" -I"$app/main" -I"$c/snapshake_core/include" \
  -I"$c/camera_link/include" -I"$c/ricoh" -I"$c/camera" -I"$c/geo" -I"$json" \
  "$c/ricoh/portable/GrApiParse.cpp" "$c/camera_link/original.cpp" \
  "$out/album.o" "$root/tests/album/test.cpp" -o "$out/test"
(cd "$out/tf" && "$out/test")

# Model card detection, sequencing and cleanup on the shared panel bus.
mkdir -p "$out/driver" "$out/freertos"
for h in esp_err driver/gpio esp_vfs_fat freertos/FreeRTOS freertos/task; do
    echo '#include "card_stubs.h"' > "$out/$h.h"
done
bsp="$root/devices/reterminal-sticky/targets/bsp"
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g \
  -I"$out" -I"$root/tests/album" -I"$bsp/include" \
  "$bsp/src/bsp_sd.c" "$root/tests/album/test_card.c" -o "$out/card"
"$out/card"
