#!/bin/bash
# The real CardsWifi.cpp and WifiControl.cpp on the PC with a fake console:
# search, password, connecting and what is left saved; writes pictures.
#   bash tools/wifi_test/test.sh [folder for the pictures] [wifi_probe2.txt]
# Needs the same as tools/pads_test/test.sh.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/wifi_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/RoundedMplus1c-Bold.ttf ~/.fonts/
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -fpermissive -w -Itools/wifi_test/stubs -Itools/pads_test -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/wifi_test/main.cpp projects/menu/src/cards/CardsWifi.cpp projects/menu/src/cards/CardsWifiDetails.cpp projects/menu/src/core/WifiControl.cpp -o "$OUT/wifi" $(pkg-config --libs cairo) -pthread
ASAN_OPTIONS=detect_leaks=0 "$OUT/wifi" "$OUT" $2
