#!/bin/bash
# The real CardsNoticeBlob.cpp on the PC (Prisma HOME 2.1): the notice's drop,
# as pictures.
#   bash tools/blob_test/test.sh [folder for the pictures]
# Needs libcairo2-dev and python3 with Pillow.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/blob_test}; mkdir -p "$OUT"
g++ -std=gnu++20 -O2 -w -Itools/blob_test/stubs -Iprojects/menu/src -Iprojects/common/include -idirafter lib/nxui/include $(pkg-config --cflags cairo) \
  tools/blob_test/main.cpp projects/menu/src/cards/CardsNoticeBlob.cpp -o "$OUT/solid" $(pkg-config --libs cairo)
"$OUT/solid" "$OUT"
python3 -c "
import glob,sys
from PIL import Image
for f in glob.glob(sys.argv[1]+'/*.ppm'): Image.open(f).save(f[:-3]+'png')" "$OUT"
