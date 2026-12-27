#!/bin/bash
# bash tools/rom_place_test/test.sh
set -e
cd "$(dirname "$0")/../.."
OUT=$(mktemp -d)
python3 tools/rom_place_test/make.py "$OUT"
# The systems, as they are in the menu, without the rest of that file.
{ echo '#include "cards/RetroSystems.hpp"'; echo 'namespace retro {'
  sed -n '/^const std::vector<System>& systems() {/,/^}/p;/^const System\* byPage/,/^}/p' projects/menu/src/cards/RetroSystems.cpp
  echo 'std::unordered_map<std::string, std::string> arcadeTitles() { return {{"mslug", "Metal Slug"}}; } }'; } > "$OUT/stub.cpp"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Itools/localsend_test/stubs -Iprojects/common/include -Iprojects/menu/src \
  tools/rom_place_test/main.cpp projects/menu/src/cards/RomPlace.cpp "$OUT/stub.cpp" -o "$OUT/t"
"$OUT/t" "$OUT"; r=$?; rm -rf "$OUT"; exit $r
