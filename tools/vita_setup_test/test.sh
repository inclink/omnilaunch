#!/bin/bash
# Preparing PS Vita (CardsVitaSetup.cpp), the way through its windows, on the PC. Nothing is downloaded.
#   bash tools/vita_setup_test/test.sh
set -e
cd "$(dirname "$0")/../.."
ROOT=$PWD; OUT=/tmp/vita_setup_test; mkdir -p "$OUT"
sed -n '/^    struct VitaSetup;/,/^    bool vistaThere() const;/p' projects/menu/src/cards/CardsHomeActivity.hpp > "$OUT/setup.inc"
g++ -std=gnu++20 -DSWITCHU_MENU -O1 -g -w -fsanitize=address,undefined -I"$OUT" -Itools/vita_setup_test/stubs -Iprojects/common/include -Iprojects/menu/src \
  tools/vita_setup_test/main.cpp projects/menu/src/cards/CardsVitaSetup.cpp projects/menu/src/core/SystemCheck.cpp -o "$OUT/t"
cd "$OUT" && ./t
