#!/bin/bash
# Draws the overlay's real frames on the PC (Ronda 80).
#   bash tools/overlay_test/test.sh <out folder> [background picture]
# Each frame is the 16-bit layer the console gets, put over the picture
# (premultiplied alpha, as the overlay writes it).
set -e
root="$(cd "$(dirname "$0")/../.." && pwd)"
out="${1:-/tmp/overlay_test}"
bg="${2:-}"
mkdir -p "$out"
g++ -std=gnu++20 -O2 -Wall -Wextra -I"$root/projects/overlay/src" -I"$root/projects/common/include" -I"$root/lib/nxui/include/nxui/third_party" \
    "$root/projects/overlay/src/draw.cpp" "$root/projects/overlay/src/ui.cpp" "$root/tools/overlay_test/main.cpp" \
    -o "$out/overlay_test"
"$out/overlay_test" "$root" "$out"
python3 - "$out" "$bg" <<'EOF'
import sys, glob, os, struct
from PIL import Image
out, bg = sys.argv[1], sys.argv[2]
if bg:
    base = Image.open(bg).convert('RGB').resize((1280, 720))
else:
    # A bright, busy stand-in for a game.
    base = Image.new('RGB', (1280, 720))
    px = base.load()
    for y in range(720):
        for x in range(1280):
            px[x, y] = ((x * 255) // 1280, (y * 255) // 720, 180 if (x // 80 + y // 80) % 2 else 90)
bpx = base.load()
for raw in sorted(glob.glob(os.path.join(out, '*.raw'))):
    data = open(raw, 'rb').read()
    img = base.copy()
    p = img.load()
    for i in range(1280 * 720):
        v = data[2 * i] | (data[2 * i + 1] << 8)
        a = (v >> 12) & 15
        if a == 0 and v == 0:
            continue
        r, g, b = v & 15, (v >> 4) & 15, (v >> 8) & 15
        x, y = i % 1280, i // 1280
        br, bgc, bb = bpx[x, y]
        k = 1 - a / 15
        p[x, y] = (int(r * 17 + br * k), int(g * 17 + bgc * k), int(b * 17 + bb * k))
    img.save(raw[:-4] + '.png')
print('pngs in', out)
EOF
