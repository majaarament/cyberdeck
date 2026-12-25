#!/bin/sh
# Builds and runs the checks that don't need a knob. usage: test/run.sh <out dir> [cover.rgb565]
set -e
cd "$(dirname "$0")/.."; OUT=${1:-/tmp/knob-shots}; mkdir -p "$OUT"
F="-std=gnu17 -Wall -Wextra -Wno-format-truncation -g -O1 -fsanitize=address,undefined -Imain -Itest/json"
gcc $F test/sim.c main/ui.c main/gfx.c main/logic.c test/json/cJSON.c -lm -o "$OUT/sim"
for a in panda cat cow; do mkdir -p "$OUT/$a"; "$OUT/sim" assets.bin $a "$OUT/$a" $2 & done; wait
