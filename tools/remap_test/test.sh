#!/bin/bash
# The real CardsRemap.cpp and core/PadRemap.cpp (what each button does) on the PC, with a pretended console.
#   bash tools/remap_test/test.sh [folder for the pictures]
# Needs the same as tools/pads_test/test.sh.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/remap_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/DejaVuSans.ttf ~/.fonts/
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -fpermissive -w -Itools/remap_test/stubs -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/remap_test/main.cpp projects/menu/src/cards/CardsRemap.cpp projects/menu/src/core/PadRemap.cpp -o "$OUT/remap" $(pkg-config --libs cairo)
ASAN_OPTIONS=detect_leaks=0 "$OUT/remap" "$OUT"
