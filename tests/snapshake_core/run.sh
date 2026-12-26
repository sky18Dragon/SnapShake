#!/bin/sh
# Build and run the snapshake_core host tests. Pass a directory to keep the
# rendered frames; build output stays outside the workspace.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
app="$root/devices/reterminal-sticky/targets/examples/epd_hello"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cc -std=c11 -O2 -g -Wall -Wextra -Werror -Wdouble-promotion -fsanitize=address,undefined \
    -I "$app/components/snapshake_core/include" \
    "$app"/components/snapshake_core/src/*.c "$root/tests/snapshake_core/test_core.c" -o "$out/test_core"
"$out/test_core" "$root/tests/snapshake_core/photos/test_portrait.pgm" "$root/tests/snapshake_core/photos/test_landscape.pgm" "$@"
