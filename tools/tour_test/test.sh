#!/bin/bash
# The welcome of a new console and the package to share, on the PC.
#   bash tools/tour_test/test.sh <OmniLaunch.zip of a release> [folder for the pictures]
# The film of turning on: python3 tools/ps3wave_test/intro.py $PWD <folder> 21 255, and FILM="<folder> 255" before this.
# Needs the same as tools/pads_test/test.sh.
set -e
ZIP=$(realpath "$1"); cd "$(dirname "$0")/../.."
OUT=${2:-/tmp/tour_test}; mkdir -p "$OUT/v" ~/.fonts; cp romfs/fonts/RoundedMplus1c-Bold.ttf ~/.fonts/; cp "$ZIP" "$OUT/pack.zip"
sed -n '/^    struct Tour {/,/^    void addShareRows/p' projects/menu/src/cards/CardsHomeActivity.hpp | grep -v addShareRows > "$OUT/tour.inc"
bash -c "$(sed -n '/^sed -n/p' tools/viewer_test/test.sh | sed "s|\$OUT|$OUT/v|")"
cp "$OUT/v/state.inc" "$OUT/state.inc"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -fpermissive -w -I"$OUT" -Itools/tour_test/stubs -Itools/viewer_test/stubs -Itools/pads_test/stubs -Iprojects/menu/src -idirafter /home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/tour_test/main.cpp projects/menu/src/cards/CardsTour.cpp projects/menu/src/cards/CardsStart.cpp projects/menu/src/cards/CardsTourScenes.cpp projects/menu/src/cards/CardsDrawings.cpp projects/menu/src/core/SharePack.cpp -o "$OUT/tour" $(pkg-config --libs cairo) -lz
ASAN_OPTIONS=detect_leaks=0 "$OUT/tour" "$OUT" ${FILM:-} | grep -v '^    '
unzip -tq "$OUT/pack.zip" && python3 -I - "$OUT/pack.zip" <<'P'
import sys, zipfile, json
z = zipfile.ZipFile(sys.argv[1]); n = z.namelist()
assert len(n) == len(set(n)) and json.loads(z.read('switch/OmniLaunch/look.json'))['cards']['accent'] == 5 and 'ESPAÑOL' in z.read('LEEME Prisma HOME.txt').decode()
print('package: OK')
P
# The settings, on a card of lies ("sdmc:" is a folder there).
g++ -std=gnu++20 -O1 -g -w -Itools/tour_test/card -Itools/localsend_test/stubs -Iprojects/common/include -Iprojects/menu/src -idirafter lib/nxui/include tools/tour_test/config.cpp projects/menu/src/core/Config.cpp projects/menu/src/core/SharePack.cpp projects/menu/src/core/PrismaFolder.cpp -o "$OUT/config" -lz
rm -rf "$OUT/card"; mkdir "$OUT/card"; (cd "$OUT/card" && ../config)
