#!/bin/bash
# Where each point of the picture lands on the screen, and what a finger there
# touches, in the four turns. Takes the real code out of both sources.
#   bash view.sh <melonDS with the patch> <deko3d>
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"; MDS="$(realpath "$1")"; DK="$(realpath "$2")"; O="$(mktemp -d)"
grep -E 'bool viewportFlipY\(\)' "$DK/source/dk_device.h" | sed 's/ const noexcept//' > "$O/flip.inc"
sed -n '/^void Rotate90DegInv/,/^void StartFrame/p' "$MDS/src/frontend/switch/Gfx.cpp" | sed '$d' > "$O/turn.inc"
sed -n '/xm4_orthographic(transformation.Projection/,/xm4_mul(transformation.Projection/p' "$MDS/src/frontend/switch/Gfx.cpp" > "$O/matrix.inc"
test -s "$O/flip.inc" -a -s "$O/turn.inc" -a -s "$O/matrix.inc"
V="$MDS/src/frontend/switch/mm_vec"
gcc -w -c "$V/mm_vec.c" -o "$O/mm.o"
g++ -std=c++17 -w -I"$O" -I"$V" "$HERE/view.cpp" "$O/mm.o" -lm -o "$O/view" && "$O/view"
G="$MDS/src/frontend/switch/Gfx.cpp"
{ sed -n '/drawCallDirty_Texture = 1/,/^std::vector<DrawCall> DrawCalls/p' "$G" | sed '1i enum {'; sed -n '/^void WaitForFenceReady/,/^void SetSampler/p' "$G" | sed '$d'; } > "$O/draw.inc"
g++ -std=c++17 -w -I"$O" "$HERE/first.cpp" -o "$O/first" && "$O/first"
