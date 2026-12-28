#!/bin/sh
# Build and run the snap_motion host tests.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
core="$root/devices/reterminal-sticky/targets/examples/epd_hello/components/snapshake_core"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cc -std=c11 -O2 -g -Wall -Wextra -Werror -Wdouble-promotion -fsanitize=address,undefined \
    -I "$core/include" "$core/src/snap_motion.c" "$root/tests/snap_motion/test_motion.c" -lm -o "$out/test_motion"
"$out/test_motion"
