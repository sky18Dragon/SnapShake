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
