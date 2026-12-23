#!/bin/bash
# The real Font.cpp on the PC, with the image memory of the console: the texts
# of a long copy must leave room for everything else (Ronda 87).
#   bash tools/font_test/test.sh [another Font.cpp and Font.hpp folder, to compare]
set -e
cd "$(dirname "$0")/../.."
OUT=$(mktemp -d); mkdir -p "$OUT/nxui/core"; cp tools/font_test/stubs/nxui/core/* "$OUT/nxui/core/"
cp "${1:-lib/nxui/include/nxui/core}/Font.hpp" "$OUT/nxui/core/"; cp "${1:-lib/nxui/src/core}/Font.cpp" "$OUT/"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -w -I"$OUT" tools/font_test/main.cpp "$OUT/Font.cpp" -o "$OUT/t" -lSDL2_ttf -lSDL2
export ASAN_OPTIONS=detect_leaks=0; bad=0
for p in 40 90 108; do for w in texts words; do "$OUT/t" romfs/fonts/DejaVuSans.ttf $p $w || bad=1; done; done
rm -rf "$OUT"; [ $bad = 0 ] && echo "FONT OK" || { echo "FONT FAILED"; exit 1; }
