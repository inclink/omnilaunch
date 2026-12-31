#!/bin/bash
# bash tools/disc_test/test.sh
set -e
cd "$(dirname "$0")/../.."
R=$PWD; OUT=$(mktemp -d); M=projects/menu/src
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Itools/localsend_test/stubs -Iprojects/common/include -I$M -idirafter lib/nxui/include \
  tools/disc_test/main.cpp $M/cards/RetroSystems.cpp $M/cards/RomPlace.cpp $M/homebrew/HomebrewUpdateCatalog.cpp -o "$OUT/t"
mkdir -p "$OUT/sdmc:/switch/OmniLaunch"; ln -s "$R/romfs/data" "$OUT/sdmc:/switch/OmniLaunch/data"
cd "$OUT"; ./t; r=$?; rm -rf "$OUT"; exit $r
