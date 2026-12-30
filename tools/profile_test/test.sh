#!/bin/bash
# The person in Settings > Home and the pictures of the console (CardsProfile.cpp), in the
# real sheet, on the PC, with invented pictures: cutting, colours, saving, and what is seen.
#   bash tools/profile_test/test.sh [folder for the pictures]
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/profile_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/DejaVuSans.ttf ~/.fonts/
S=projects/menu/src
sed -n '/^    struct ProfileFacts {/,/^    void drawFaces(/p' $S/cards/CardsHomeActivity.hpp > "$OUT/state.inc"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -w -I"$OUT" -Itools/profile_test/stubs -Itools/pads_test/stubs -I$S -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/profile_test/main.cpp $S/cards/CardsProfile.cpp $S/cards/CardsSheet.cpp -o "$OUT/profile" $(pkg-config --libs cairo) -pthread
ASAN_OPTIONS=detect_leaks=0 "$OUT/profile" "$OUT" "$PWD"
