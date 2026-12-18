#!/bin/bash
# The real CardsSheet.cpp on the PC (Ronda 72): group titles in Settings.
#   bash tools/settings_test/test.sh [folder for the pictures]
# Needs libcairo2-dev and nlohmann-json3-dev.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/settings_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/DejaVuSans.ttf ~/.fonts/ && fc-cache -f >/dev/null 2>&1 || true
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -w -Itools/settings_test/stubs -Itools/settings_test -Iprojects/menu/src -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/settings_test/main.cpp projects/menu/src/cards/CardsSheet.cpp -o "$OUT/sheet" $(pkg-config --libs cairo)
ASAN_OPTIONS=detect_leaks=0 "$OUT/sheet" "$OUT"
