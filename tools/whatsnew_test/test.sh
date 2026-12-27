#!/bin/bash
# The real screen that tells what is new (CardsWhatsNew.cpp) with romfs/notes/novedades.json, on the PC.
#   bash tools/whatsnew_test/test.sh [folder for the pictures]
# Needs the same as tools/pads_test/test.sh.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/whatsnew_test}; mkdir -p "$OUT/v" ~/.fonts; cp romfs/fonts/RoundedMplus1c-Bold.ttf ~/.fonts/
sed -n '/^    struct WhatsNew {/,/^    void drawWhatsNew/p' projects/menu/src/cards/CardsHomeActivity.hpp > "$OUT/news.inc"
bash -c "$(sed -n '/^sed -n/p' tools/viewer_test/test.sh | sed "s|\$OUT|$OUT/v|")"
cp "$OUT/v/state.inc" "$OUT/state.inc" # what the Gallery stand-in asks for
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -fpermissive -w -I"$OUT" -Itools/whatsnew_test/stubs -Itools/viewer_test/stubs -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/whatsnew_test/main.cpp projects/menu/src/cards/CardsWhatsNew.cpp -o "$OUT/news" $(pkg-config --libs cairo)
ASAN_OPTIONS=detect_leaks=0 "$OUT/news" "$OUT"
