#!/bin/bash
# The Guide and the cards of the first time, on the PC.
#   bash tools/guide_test/test.sh [folder for the pictures]
# Needs the same as tools/pads_test/test.sh.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/guide_test}; mkdir -p "$OUT/v" ~/.fonts; cp romfs/fonts/RoundedMplus1c-Bold.ttf ~/.fonts/
sed -n '/^    struct Guide {/,/^    void drawTip(/p' projects/menu/src/cards/CardsHomeActivity.hpp > "$OUT/guide.inc"
bash -c "$(sed -n '/^sed -n/p' tools/viewer_test/test.sh | sed "s|\$OUT|$OUT/v|")"
cp "$OUT/v/state.inc" "$OUT/state.inc" # what the Gallery stand-in asks for
g++ -std=gnu++20 -DSWITCHU_MENU -O1 -g -fsanitize=address,undefined -fpermissive -w -I"$OUT" -Itools/guide_test/stubs -Itools/viewer_test/stubs -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/guide_test/main.cpp projects/menu/src/cards/CardsGuide.cpp projects/menu/src/cards/CardsFirstTime.cpp projects/menu/src/cards/CardsDrawings.cpp -o "$OUT/guide" $(pkg-config --libs cairo)
ASAN_OPTIONS=detect_leaks=0 "$OUT/guide" "$OUT" | sort | uniq -c
