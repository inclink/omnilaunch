#!/bin/bash
# The deko3d Prisma DS is built with had the up and down of the picture the
# wrong way round (Prisma HOME 3.5: menus and backgrounds upside down, touch
# off). Its author fixed it in devkitPro/deko3d 373bfd4 (2026-10-17); that one
# line, on the commit the emulator needs.
#   bash deko3d-upright.sh <deko3d folder>
set -e
F="$1/source/dk_device.h"
RIGHT='return isYAxisPointsDown() == isOriginLowerLeft();'
sed -i 's/return !isYAxisPointsDown() ^ !isOriginLowerLeft();/'"$RIGHT"'/' "$F"
grep -qF "$RIGHT" "$F" || { echo "deko3d changed: check viewportFlipY in $F"; exit 1; }
