#!/bin/bash
# The PlayStation 3's wave (Ronda 106): Prisma's simulation and shaders next to the original's pictures, seven looks.
#   git clone https://github.com/bungholesurfers/Nagare <folder>   (commit f549bf8)
#   bash tools/ps3wave_test/test.sh <folder>/ps3xmbwave [folder for the pictures]
# Needs node, Chrome (playwright), pip install moderngl numpy pillow, and libEGL with Mesa.
set -e
cd "$(dirname "$0")"
ROOT=$(cd ../.. && pwd); OUT=${2:-/tmp/ps3wave_test}; mkdir -p "$OUT"
node bake.js "$1" "$OUT/data.inc"; cmp "$OUT/data.inc" "$ROOT/projects/menu/src/cards/Ps3WaveData.inc"
python3 original.py "$1" "$OUT"
python3 ours.py "$ROOT" "$OUT"
python3 flakes.py "$ROOT" "$1" "$OUT"
