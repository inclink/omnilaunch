#!/bin/bash
# The top screen on the TV, without a console or a TV: PrismaTv.cpp sends a made
# up picture to the real channel (projects/roku), run by a Roku simulator.
#   bash tools/ds_test/tv.sh <melonDS with the patch> [seconds]
# Needs: npm i -g brs-node brighterscript (or their folder in PATH), ip route.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"; S="$1/src/frontend/switch"; T="${2:-24}"; O="${O:-/tmp/ds_tv}"
mkdir -p "$O"
g++ -std=c++17 -O2 -Wall -I"$S" "$HERE/tv.cpp" "$S/PrismaTv.cpp" -lz -lpthread -o "$O/tv"
bash "$HERE/../../projects/roku/pack.sh" "$O/prisma-ds-roku.zip"
"$O/tv" "$T" > "$O/console.txt" & P=$!
timeout "$((T + 2))" script -qec "brs-cli -a 80 $O/prisma-ds-roku.zip" "$O/roku.txt" </dev/null >/dev/null 2>&1 || true
wait $P; cat "$O/console.txt"
grep -aiE 'error|runtime|invalid' "$O/roku.txt" | head || true
[ "$(grep -c ': connected' "$O/console.txt")" -ge 2 ] && echo "tv: OK"
