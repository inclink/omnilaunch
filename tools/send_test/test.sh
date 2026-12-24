#!/bin/bash
# The real CardsSendPanel.cpp, CardsGift.cpp, CardsStorage.cpp and the copy animation of CardsChrome.cpp on the
# PC: keys and touch of the window, the card that arrives, its ribbon, the storage screen, and pictures.
#   bash tools/send_test/test.sh [folder for the pictures]
# Needs the same as tools/pads_test/test.sh.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/send_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/RoundedMplus1c-Bold.ttf ~/.fonts/
sed -n '/^    struct Transfer {/,/^    Transfer m_transfer;/p;/^    struct SendPanel {/,/^    void dropIncomingCard/p' projects/menu/src/cards/CardsHomeActivity.hpp > "$OUT/state.inc"
sed -n '/^void CardsChrome::drawConsoleIcon/,/^void CardsChrome::drawWave/p' projects/menu/src/cards/CardsChrome.cpp | sed '$d' | sed 's/kWhite/CardsChrome::kWhite/g;s/CardsChrome::CardsChrome::/CardsChrome::/g' > "$OUT/route.inc"
sed -n '/^std::string CardsHomeActivity::transferWhat/,/^}/p;/^std::string CardsHomeActivity::transferCount/,/^}/p' projects/menu/src/cards/CardsSendGame.cpp > "$OUT/words.inc"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -fpermissive -w -DSWITCHU_MENU -I"$OUT" -Itools/send_test/stubs -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/send_test/main.cpp projects/menu/src/cards/{CardsSendPanel,CardsGift,CardsStorage}.cpp -o "$OUT/send" $(pkg-config --libs cairo)
ASAN_OPTIONS=detect_leaks=0 "$OUT/send" "$OUT"
