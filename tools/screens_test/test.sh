#!/bin/bash
# The real CardsSettingsScreens.cpp (Ronda 74) on the PC with a fake HOME:
# external storage, SteamGridDB and updates; writes pictures.
#   bash tools/screens_test/test.sh [folder for the pictures]
# Needs the same as tools/pads_test/test.sh.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/screens_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/DejaVuSans.ttf ~/.fonts/; fc-cache -f >/dev/null 2>&1 || true
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -fpermissive -w -Itools/screens_test/stubs -Itools/screens_test -Iprojects/menu/src -Iprojects/common/include -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/screens_test/main.cpp projects/menu/src/cards/CardsSettingsScreens.cpp projects/menu/src/cards/CardsNoticeBlob.cpp projects/menu/src/cards/CardsSettingsUpdates.cpp projects/menu/src/core/UpdateSource.cpp -o "$OUT/screens" $(pkg-config --libs cairo) -pthread
ASAN_OPTIONS=detect_leaks=0 "$OUT/screens" "$OUT"
