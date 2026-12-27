#!/bin/bash
# The animated backgrounds of the music player on the PC: pictures (.ppm) and
# their size (a frame of the menu has room for 32768 corners, all included).
#   bash tools/scenes_test/test.sh [folder for the pictures]
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/scenes_test}; mkdir -p "$OUT"
g++ -std=gnu++20 -O2 -Wall -Itools/scenes_test/stubs -Iprojects/menu/src -idirafter lib/nxui/include tools/scenes_test/main.cpp projects/menu/src/cards/Cards{Synthwave,NeonWaves,Record,SilkWaves}.cpp -o "$OUT/scenes"
"$OUT/scenes" "$OUT"
