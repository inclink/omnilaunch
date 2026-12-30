#!/bin/bash
# A finger from the edge of the screen (EdgeSwipe.hpp, CardsSwipe.cpp), with its pictures.
#   bash tools/touch_test/test.sh [folder for the pictures]
# Needs the same as tools/pads_test/test.sh. What is behind and in front comes from home_test and settings_test.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/touch_test}; mkdir -p "$OUT/home" "$OUT/settings"
bash tools/home_test/test.sh "$OUT/home" >/dev/null; bash tools/settings_test/test.sh "$OUT/settings" >/dev/null
S=projects/menu/src/cards
sed -n '/^    struct Swipe {/,/^    void drawSwipeMark/p' $S/CardsHomeActivity.hpp | grep -v 'onBareHome' > "$OUT/swipe.inc"
{ echo '#include "cards/CardsHomeActivity.hpp"'; echo '#include <nxui/core/GpuDevice.hpp>'; sed -n '/^namespace cards {/,$p' $S/CardsSwipe.cpp | sed '/^bool CardsHomeActivity::onBareHome/,/^}/d;/^#ifdef SWITCHU_MENU/,/^#endif/d'; } > "$OUT/swipe.cpp"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -fpermissive -w -I"$OUT" -Itools/touch_test/stubs -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/touch_test/main.cpp "$OUT/swipe.cpp" -o "$OUT/touch" $(pkg-config --libs cairo)
ASAN_OPTIONS=detect_leaks=0 "$OUT/touch" "$OUT" "$OUT/home/0-home.png" "$(ls "$OUT"/settings/*-pantalla-fila.png | head -1)"
