#!/bin/bash
# The graphics tweaks (core/Tweaks) with every file of the list, on the PC.
#   git clone --depth 1 https://github.com/ChanseyIsTheBest/NX-60FPS-RES-GFX-Cheats /tmp/tweaks-list
#   bash tools/tweaks_test/test.sh /tmp/tweaks-list [tell: also how each name was understood]
set -e
cd "$(dirname "$0")/../.."
OUT=/tmp/tweaks_test; mkdir -p "$OUT"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -Wno-maybe-uninitialized -fsanitize=address,undefined -Iprojects/menu/src tools/tweaks_test/main.cpp projects/menu/src/core/Tweaks.cpp -o "$OUT/t"
"$OUT/t" "$@"
# Its sheet, drawn (needs the same as tools/settings_test/test.sh). Pictures in /tmp/tweaks_test.
sed -n '/^    struct TweakSheet;/,/^    void finishTweaks(/p' projects/menu/src/cards/CardsHomeActivity.hpp > "$OUT/tweaks.inc"
g++ -std=gnu++20 -O1 -g -w -fsanitize=address,undefined -I"$OUT" -Itools/tweaks_test/stubs -Itools/settings_test/stubs -Itools/settings_test -Iprojects/menu/src -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/tweaks_test/screen.cpp projects/menu/src/cards/CardsSheet.cpp projects/menu/src/core/Tweaks.cpp -o "$OUT/screen" $(pkg-config --libs cairo)
ln -sfn "$PWD/romfs" "$OUT/romfs"; ln -sfn "$PWD/romfs" "$OUT/romfs:"
cd "$OUT" && ASAN_OPTIONS=detect_leaks=0 ./screen "$1" "$OUT"
