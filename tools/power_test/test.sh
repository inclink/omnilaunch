#!/bin/bash
# The real "off without a dry cut" of CardsHomePower.cpp on the PC, with a fake
# daemon and game: every road out, and pictures of the screen.
#   bash tools/power_test/test.sh [folder for the pictures]
# Needs libcairo2-dev, nlohmann-json3-dev and /home/claude/libnx (tools/claude/setup.sh).
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/power_test}; mkdir -p "$OUT/sdmc:/config/OmniLaunch/cart_install" ~/.fonts; cp romfs/fonts/RoundedMplus1c-Bold.ttf ~/.fonts/
sed -n '/Off without a dry cut/,/^bool CardsHomeActivity::handlePowerInput/p' projects/menu/src/cards/CardsHomePower.cpp | sed '$d' > "$OUT/power.inc"
sed -n '/struct PowerOut {/,/} m_powerOut;/p' projects/menu/src/cards/CardsHomeActivity.hpp > "$OUT/state.inc"
g++ -std=gnu++20 -O1 -Wall -DSWITCHU_MENU -I"$OUT" -Iprojects/menu/src $(pkg-config --cflags cairo) tools/power_test/main.cpp -o "$OUT/power" $(pkg-config --libs cairo)
cp romfs/i18n/es-ES.json "$OUT/"; cp romfs/icons/cards/power.png romfs/icons/cards/restart.png "$OUT/"
cd "$OUT" && ./power
