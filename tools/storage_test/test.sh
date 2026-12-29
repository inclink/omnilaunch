#!/bin/bash
# Settings > Storage on the PC (4.5): the real CardsStorage.cpp over a card with
# files that are really deleted, and pictures of it.
#   bash tools/storage_test/test.sh [folder]
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/storage_test}; mkdir -p "$OUT/card" ~/.fonts; cp romfs/fonts/DejaVuSans.ttf ~/.fonts/; ln -sfn "$PWD/romfs" "$OUT/card/romfs"
sed -n '/^    struct StorageItem;/,/^    std::vector<std::uint64_t> m_storageGone/p' projects/menu/src/cards/CardsHomeActivity.hpp | awk '/void open|Activity/{next}1' > "$OUT/storage.inc"
g++ -std=gnu++20 -DSWITCHU_MENU -O1 -g -fsanitize=address,undefined -fpermissive -w -I"$OUT" -Itools/storage_test/stubs -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/storage_test/main.cpp projects/menu/src/cards/CardsStorage.cpp -o "$OUT/storage" $(pkg-config --libs cairo) -pthread
cd "$OUT/card" && ASAN_OPTIONS=detect_leaks=0 ../storage "$OUT"
