#!/bin/bash
# Mods of the games (core/GameMods) and their sheet, on the PC. Needs the same as
# tools/settings_test/test.sh. Pictures in /tmp/mods_test.
#   bash tools/mods_test/test.sh
set -e
cd "$(dirname "$0")/../.."
OUT=/tmp/mods_test; mkdir -p "$OUT"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -Iprojects/menu/src tools/mods_test/main.cpp projects/menu/src/core/GameMods.cpp -o "$OUT/t"
(cd "$OUT" && ./t)
sed -n '/^    struct ModSheet;/,/^    void finishMods(/p' projects/menu/src/cards/CardsHomeActivity.hpp > "$OUT/mods.inc"
g++ -std=gnu++20 -O1 -g -w -fsanitize=address,undefined -I"$OUT" -Itools/mods_test/stubs -Itools/tweaks_test/stubs -Itools/settings_test/stubs -Itools/settings_test -Iprojects/menu/src -idirafter lib/nxui/include -idirafter projects/common/include \
  $(pkg-config --cflags cairo) tools/mods_test/screen.cpp projects/menu/src/cards/CardsSheet.cpp projects/menu/src/core/GameMods.cpp -o "$OUT/screen" $(pkg-config --libs cairo)
ln -sfn "$PWD/romfs" "$OUT/romfs"
cd "$OUT" && ASAN_OPTIONS=detect_leaks=0 ./screen "$OUT"
