#!/bin/bash
# Prisma DS without a console: the rules that turn the picture, and its core
# (open BIOS, .zip, JIT, going back to where it was left) on an emulated ARM.
#   bash tools/ds_test/test.sh <free test program .nds, e.g. RockPolish/rockwrestler>
# Needs: apt-get install g++-aarch64-linux-gnu qemu-user-static cmake
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"; ROM="$(realpath "$1")"; W=${W:-/tmp/ds_test}
mkdir -p "$W"; cd "$W"
COMMIT=$(sed -n 's/^COMMIT=//p' "$HERE/../../projects/ds/build.sh")
if [ ! -d mds ]; then
  git clone -q https://github.com/ArcDelta/melonDS mds
  git clone -q --depth 1 https://github.com/madler/zlib zl
fi
(cd mds && git checkout -q -f "$COMMIT" && git clean -qfd -e a && git apply "$HERE/../../projects/ds/prisma-ds.patch")
g++ -std=c++17 -Imds/src/frontend/switch "$HERE/tilt.cpp" -o tilt && ./tilt
# The picture and the finger: deko3d's own rule, melonDS's own matrices and turns.
DEKO3D=$(sed -n 's/^DEKO3D=//p' "$HERE/../../projects/ds/build.sh")
[ -d dk ] || git clone -q https://github.com/RSDuck/deko3d dk
(cd dk && git checkout -q -f "$DEKO3D"); bash "$HERE/../../projects/ds/deko3d-upright.sh" dk
bash "$HERE/view.sh" mds dk
# The console's renderer out, the plain one in.
sed -i -e '/Deko.h"/d' -e 's/GPU2D::DekoRenderer/GPU2D::SoftRenderer/; s/GPU3D::DekoRenderer/GPU3D::SoftRenderer/' mds/src/GPU.cpp
X=aarch64-linux-gnu
(cd zl; for f in adler32 crc32 inflate inffast inftrees zutil; do $X-gcc -O2 -c $f.c -o $f.o; done; $X-ar rcs libz.a *.o)
cp zl/zlib.h zl/zconf.h mds/src/
cmake -S mds -B mds/a -DENABLE_OGLRENDERER=OFF -DBUILD_QT_SDL=OFF -DBUILD_SWITCH=OFF -DENABLE_DEKOGPU=OFF -DCMAKE_BUILD_TYPE=Release \
  -DENABLE_LTO=OFF -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 -DCMAKE_C_COMPILER=$X-gcc -DCMAKE_CXX_COMPILER=$X-g++ -DCMAKE_ASM_COMPILER=$X-gcc >/dev/null
make -C mds/a core -j"$(nproc)" >/dev/null
build() { $X-g++ -std=c++17 -O2 -w -DJIT_ENABLED -DARCHITECTURE_ARM64=1 -DMELONDS_VERSION='"x"' -Imds/src -Imds/src/frontend -Imds/src/frontend/switch "$HERE/$1.cpp" \
  mds/src/frontend/Util_ROM.cpp mds/src/frontend/Util_Audio.cpp mds/a/src/libcore.a "$(find mds/a -name libteakra.a)" zl/libz.a -static -lpthread -o "$1"; }
build core; build geometry
qemu-aarch64-static ./geometry 2>/dev/null | grep geometry
cp "$ROM" game.nds; python3 -c "import zipfile;z=zipfile.ZipFile('zipped.zip','w',zipfile.ZIP_DEFLATED);z.write('game.nds','folder/game.nds')"
for t in "game.nds plain 0" "game.nds jit 1" "zipped.zip zip 1"; do
  set -- $t; echo "== $t"; qemu-aarch64-static ./core $1 $2 $3 120 2>/dev/null | grep -E '^load|screen|^resume|^after'
done
