#!/bin/bash
# The play activity screen on the PC: rules and pictures. Usage: tools/activity_test/test.sh [folder]
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/activity_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/RoundedMplus1c-Bold.ttf ~/.fonts/
{ printf '#include <cstdint>\n#include <cstdio>\n#include <string>\nnamespace switchu::menu::playtime {\nconstexpr std::uint64_t kNanosecondsPerMinute = 60000000000ULL;\n'; sed -n '/^std::string format(/,/^}/p' projects/menu/src/core/PlayTime.cpp; echo '}'; } > "$OUT/format.cpp"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -fpermissive -w -DSWITCHU_MENU -Itools/activity_test/stubs -Itools/send_test/stubs -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/activity_test/main.cpp projects/menu/src/cards/CardsActivity.cpp "$OUT/format.cpp" -o "$OUT/activity" $(pkg-config --libs cairo)
ASAN_OPTIONS=detect_leaks=0 "$OUT/activity" "$OUT"
