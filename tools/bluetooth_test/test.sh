#!/bin/bash
# Settings > Bluetooth (CardsBluetooth.cpp), About and its surprise (CardsEgg.cpp) in the real
# sheet, on the PC, with a radio that does what the test says.
#   bash tools/bluetooth_test/test.sh [folder for the pictures]
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/bluetooth_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/DejaVuSans.ttf ~/.fonts/
S=projects/menu/src/cards
{ sed -n '/^    std::vector<CardsSheet::Row> bluetoothRows();/,/^    void readBluetooth();/p;/^    void knockEgg();/,/m_egg;$/p' $S/CardsHomeActivity.hpp; } > "$OUT/state.inc"
{ echo '#include "cards/CardsHomeActivity.hpp"'; echo 'namespace cards {'; sed -n '/^void CardsHomeActivity::addAboutSettings/,/^    title(i18n.tr("cards.about_console"/p' $S/CardsSettingsSystem.cpp; echo '    all["about"] = std::move(s); } }'; } > "$OUT/about.cpp"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -w -I"$OUT" -Itools/bluetooth_test/stubs -Itools/settings_test/stubs -Itools/settings_test -Iprojects/menu/src -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/bluetooth_test/main.cpp "$OUT/about.cpp" $S/CardsBluetooth.cpp $S/CardsEgg.cpp $S/CardsSheet.cpp -o "$OUT/bt" $(pkg-config --libs cairo)
ASAN_OPTIONS=detect_leaks=0 "$OUT/bt" "$OUT"
