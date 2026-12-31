#!/bin/bash
# The menu of Prisma DS on the PC. Pictures in /tmp/ds_menu.
#   bash tools/ds_test/menu/test.sh <melonDS with the patch>
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"; M="$(realpath "$1")"; mkdir -p /tmp/ds_menu
g++ -std=c++17 -O1 -g -w -fsanitize=address,undefined -I"$HERE/stubs" -I"$HERE/../gpu/stubs" -I"$M/src/frontend/switch" -I"$M/src" $(pkg-config --cflags cairo) "$HERE/main.cpp" "$M/src/frontend/switch/PrismaMenu.cpp" -o /tmp/ds_menu/t $(pkg-config --libs cairo)
ASAN_OPTIONS=detect_leaks=0 /tmp/ds_menu/t
