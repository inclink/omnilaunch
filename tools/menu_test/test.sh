#!/bin/bash
# The real CardsCardMenuView.cpp (the + menu of a card) on the PC: keys, touch and pictures of each tab.
#   bash tools/menu_test/test.sh [folder for the pictures]
# Needs the same as tools/pads_test/test.sh.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/menu_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/DejaVuSans.ttf ~/.fonts/
{ echo "    void finishCardOptions(); void showCardOptTab(int tab, int sel, int dir); void runCardOption(int item); bool handleCardOptionsInput(nxui::Input& in); void drawCardOptions(nxui::Renderer& ren);"
  sed -n '/^    struct CardOptReturn {/,/^    } m_cardOptReturn;/p;/^    struct CardOptionItem {/,/^    bool m_cardOptSystem/p' projects/menu/src/cards/CardsHomeActivity.hpp | grep -v addReceiveOptions; } > "$OUT/state.inc"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -fpermissive -w -I"$OUT" -Itools/menu_test/stubs -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/menu_test/main.cpp projects/menu/src/cards/CardsCardMenuView.cpp -o "$OUT/menu" $(pkg-config --libs cairo)
ASAN_OPTIONS=detect_leaks=0 "$OUT/menu" "$OUT"
