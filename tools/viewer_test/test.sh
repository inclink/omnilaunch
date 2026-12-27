#!/bin/bash
# The real Gallery on the PC: its grid (CardsGallery.cpp) and one photo or video on the whole screen (CardsViewer.cpp):
# the way in and out, buttons, one and two fingers, marking, sizes, and pictures.
#   bash tools/viewer_test/test.sh [folder for the pictures]
# Needs the same as tools/pads_test/test.sh.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/viewer_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/DejaVuSans.ttf ~/.fonts/
sed -n '/^    struct ShareShot {/,/^    void closeGalleryPlayer/p;/^    std::map<int, ShareThumb> m_shareThumbs/p;/^    int m_sharePickBg/p;/^    \/\/ One photo or video, whole screen/,/^    int shareNeighbor(/p' projects/menu/src/cards/CardsHomeActivity.hpp | grep -v 'void \(closeGalleryPlayer\|openShare\|requestGalleryDelete\|startGalleryDelete\|stopGalleryVideo\|applyAlbumFilter\|openGamePanel\|pickAlbumGame\|handleGamePanelInput\|drawGamePanel\)(\|albumGameName(\|static bool inAlbum' > "$OUT/state.inc"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -fpermissive -w -I"$OUT" -Itools/viewer_test/stubs -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/viewer_test/main.cpp -x c++ <(sed 's/^#include "\(CardsHome[A-Za-z]*\).hpp"/#include "cards\/\1.hpp"/' projects/menu/src/cards/CardsViewer.cpp) -x c++ projects/menu/src/cards/CardsGallery.cpp projects/menu/src/cards/CardsGalleryWindows.cpp -o "$OUT/viewer" $(pkg-config --libs cairo)
ASAN_OPTIONS=detect_leaks=0 "$OUT/viewer" "$OUT"
