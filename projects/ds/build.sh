#!/bin/bash
# Prisma DS (OmniLaunch-Mod): melonDS for Switch (GPL-3.0; Arisotura, Hydr8gon,
# RSDuck, Gheovgos), with its JIT. HOME opens the Nintendo DS games with it.
# The patch: opens the game HOME asks for and goes on where it was left, needs
# no files of a console (open BIOS by Gilead Kutnick), reads .zip, brings the
# saves of RetroArch, turns with the console, and speaks Spanish.
# Runs inside the devkitpro/devkita64 container, apart from the menu's build:
# it needs its own copy of deko3d.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-/tmp/prisma-ds}"
COMMIT=831b7c7879af8dba221fe3b4f71c43cd3097fd8d
DEKO3D=4a37258fae8e6d3ed5f54dd4beb8c077a076da30
DEKOTOOLS=c15523cea963c04fad77a46f23c3a96d26a86ab9

apt-get update -qq
apt-get install -y -qq cmake ninja-build meson bison flex python3-mako gcc g++ >/dev/null
rm -rf "$WORK"
mkdir -p "$WORK"
cd "$WORK"

git clone --quiet https://github.com/fincs/dekotools
(cd dekotools && git checkout --quiet "$DEKOTOOLS" && meson setup build >/dev/null && ninja -C build && cp build/dekodef build/dekomme /usr/bin/)
git clone --quiet https://github.com/RSDuck/deko3d
(cd deko3d && git checkout --quiet "$DEKO3D")
bash "$HERE/deko3d-upright.sh" deko3d
(cd deko3d && make -j"$(nproc)" >/dev/null && cp lib/libdeko3d.a "$DEVKITPRO/libnx/lib/")

git clone --quiet https://github.com/ArcDelta/melonDS
cd melonDS
git checkout --quiet "$COMMIT"
git submodule update --init --recursive --quiet
git apply "$HERE/prisma-ds.patch"
cmake -B build -DENABLE_OGLRENDERER=OFF -DBUILD_QT_SDL=OFF -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/Toolchain-cross-Switch.cmake"
make -C build -j"$(nproc)"
mkdir -p "$HERE/out"
cp "$(find build -name '*.nro' | head -n 1)" "$HERE/out/prisma-ds.nro"
cp "$(find build -name melonDS.elf | head -n 1)" "$HERE/out/prisma-ds.elf" # its names, for symbolize.yml
ls -la "$HERE/out"
