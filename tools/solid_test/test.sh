#!/bin/bash
# The real CardsSolid.cpp and CardsNoticeBlob.cpp on the PC (Prisma HOME 2.1):
# the game's box, the game card and the notice's drop, as pictures.
#   bash tools/solid_test/test.sh [folder for the pictures]
# Needs libcairo2-dev and python3 with Pillow.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/solid_test}; mkdir -p "$OUT"
python3 - "$OUT" <<'PY'
import sys
from PIL import Image, ImageDraw
im = Image.new("RGBA", (400, 560)); d = ImageDraw.Draw(im)
for y in range(560): d.line([(0, y), (400, y)], fill=(40 + y // 5, 90, 200 - y // 4, 255))
d.ellipse((90, 150, 310, 370), fill=(255, 214, 90, 255)); d.rectangle((40, 440, 360, 500), fill=(255, 255, 255, 255)); d.rectangle((20, 20, 380, 540), outline=(255, 255, 255, 255), width=4)
im.save(sys.argv[1] + "/art.png")
PY
g++ -std=gnu++20 -O2 -w -Itools/solid_test/stubs -Iprojects/menu/src -Iprojects/common/include -idirafter lib/nxui/include $(pkg-config --cflags cairo) \
  tools/solid_test/main.cpp projects/menu/src/cards/{CardsSolid,CardsNoticeBlob}.cpp -o "$OUT/solid" $(pkg-config --libs cairo)
"$OUT/solid" "$OUT"
python3 -c "
import glob,sys
from PIL import Image
for f in glob.glob(sys.argv[1]+'/*.ppm'): Image.open(f).save(f[:-3]+'png')" "$OUT"
