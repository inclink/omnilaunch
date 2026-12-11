#!/bin/bash
# Prisma TV (OmniLaunch-Mod): a TV-style build of TsVitch (GPL-3.0,
# github.com/giovannimirulla/tsvitch). It opens straight into the last
# channel, Up / Down and L / R change channel with a number banner, and it
# comes with Pluto TV Mexico as its channel list. No accounts, ads or
# upstream update checks. Runs inside the devkitpro/devkita64 container.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-/tmp/prisma-tv}"
UPSTREAM=https://github.com/giovannimirulla/tsvitch.git
COMMIT=8965bfd3adafdadb0d4ec9d689a7b860d158e787
M3U8="${PRISMA_TV_M3U8:-https://raw.githubusercontent.com/BuddyChewChew/pluto/main/pluto_mx.m3u}"

rm -rf "$WORK"
git clone --quiet "$UPSTREAM" "$WORK"
cd "$WORK"
git checkout --quiet "$COMMIT"
git submodule update --init --recursive --quiet
git config --global --add safe.directory "$WORK" || true
git apply "$HERE/prisma-tv.patch"
cp "$HERE/icon.jpg" resources/icon/icon.jpg

# The same prebuilt ffmpeg / mpv packages upstream builds with.
dkp-pacman -Syu --noconfirm
BASE_URL="https://github.com/xfangfang/wiliwili/releases/download/v0.1.0/"
for PKG in switch-libass-0.17.1-1-any.pkg.tar.zst switch-ffmpeg-6.1-5-any.pkg.tar.zst \
           switch-libmpv-0.36.0-2-any.pkg.tar.zst; do
    curl -sSLO "${BASE_URL}${PKG}"
    dkp-pacman -U --noconfirm "${PKG}"
done

cmake -B build -DCMAKE_BUILD_TYPE=Release -DPLATFORM_SWITCH=ON -DBUILTIN_NSP=OFF \
      -DBRLS_UNITY_BUILD=OFF -DANALYTICS=OFF -DM3U8_URL="$M3U8"
make -C build TsVitch.nro -j"$(nproc)"

mkdir -p "$HERE/out/switch/PrismaTV"
cp build/TsVitch.nro "$HERE/out/switch/PrismaTV/PrismaTV.nro"
echo "Prisma TV built: $HERE/out/switch/PrismaTV/PrismaTV.nro"
