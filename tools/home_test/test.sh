#!/bin/bash
# The real library (CardsLibrary.cpp), the row's comings and goings, the tabs, a game card pulled out and the
# row under it, on the PC, with invented games: numbers checked and strips of pictures.
#   bash tools/home_test/test.sh [folder for the pictures]
# Needs the same as tools/pads_test/test.sh.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/home_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/DejaVuSans.ttf ~/.fonts/
S=projects/menu/src/cards
sed -n '/^    struct CardSeat {/,/^    float m_libraryClosedAt/p' $S/CardsHomeActivity.hpp | sed '/struct WarmIcons/,/^    };/d' | grep -v 'cardPresence\|warmSettings\|m_warm' > "$OUT/state.inc"
sed -n '/^    struct TabMove {/,/^    void drawTabMove/p' $S/CardsHomeActivity.hpp > "$OUT/tabs.inc"
sed -n '/^    struct Dock {/,/dockIcon(const/p' $S/CardsHomeActivity.hpp > "$OUT/dock.inc"
{ echo '#include "cards/CardsHomeActivity.hpp"'; echo '#define SWITCHU_MENU'; echo 'namespace cards {'
  sed -n '/^\/\/ Back from the library (2.9)/,/^\/\/ Icons that are still loading/p;/^namespace {$/,/^void CardsHomeActivity::drawCard(/{/drawCard(/d;p};/^void CardsHomeActivity::drawHintChips/,/^}/p' $S/CardsHomeDraw.cpp
  sed -n '/^\/\/ A game card pulled out (3.1)/,$p' $S/CardsHomeGameCard.cpp | grep -v '^} // namespace cards'; sed -n '/^bool CardsHomeActivity::canCloseChosen/,/^}/p;/^void CardsHomeActivity::drawPanel(/,/^}/p' $S/CardsHomePanel.cpp
  sed -n '/^constexpr float kBarAt/,/^float smooth/p;/^float CardsHomeActivity::buildFocusAt/p;/^float CardsHomeActivity::buildK/,/^}/p;/^bool CardsHomeActivity::buildCard/,/^}/p' $S/CardsTour.cpp; echo 'namespace {'; sed -n '/^float mix/p' $S/CardsDrawings.cpp; echo '}'; sed -n '/^void CardsHomeActivity::drawBuildShine/,/^}/p' $S/CardsTourScenes.cpp; echo '}'; } > "$OUT/parts.cpp"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -fpermissive -w -I"$OUT" -Itools/home_test/stubs -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/home_test/main.cpp "$OUT/parts.cpp" $S/CardsLibrary.cpp $S/CardsTabMove.cpp $S/CardsDock.cpp $S/CardsTouch.cpp $S/CardsLayout.cpp projects/menu/src/core/VitaGames.cpp -o "$OUT/home" $(pkg-config --libs cairo) -lz
ASAN_OPTIONS=detect_leaks=0 "$OUT/home" "$OUT"
