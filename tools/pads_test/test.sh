#!/bin/bash
# The real CardsPads.cpp on the PC with a fake console: checks order, gaps,
# buzz and search, and writes pictures of each step.
#   bash tools/pads_test/test.sh [folder for the pictures]
# Needs libcairo2-dev, nlohmann-json3-dev and /home/claude/libnx (tools/claude/setup.sh).
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/pads_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/RoundedMplus1c-Bold.ttf ~/.fonts/
g++ -std=gnu++20 -O1 -fpermissive -w -Itools/pads_test -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/pads_test/main.cpp projects/menu/src/cards/CardsPads.cpp -o "$OUT/pads" $(pkg-config --libs cairo)
"$OUT/pads" "$OUT"
