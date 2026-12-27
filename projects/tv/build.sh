#!/bin/bash
# Prisma TV (OmniLaunch-Mod): a TV-style build of TsVitch (GPL-3.0,
# github.com/giovannimirulla/tsvitch). It opens straight into the last
# channel and works like a TV remote. Channels and the guide come straight
# from Pluto TV with the app's own session (shared, pre-made playlists stop
# after a few seconds). No accounts, ads or upstream update checks.
# Runs inside the devkitpro/devkita64 container.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-/tmp/prisma-tv}"
UPSTREAM=https://github.com/giovannimirulla/tsvitch.git
COMMIT=8965bfd3adafdadb0d4ec9d689a7b860d158e787
M3U8="${PRISMA_TV_M3U8:-pluto://mx}"

rm -rf "$WORK"
git clone --quiet "$UPSTREAM" "$WORK"
cd "$WORK"
git checkout --quiet "$COMMIT"
git submodule update --init --recursive --quiet
git config --global --add safe.directory "$WORK" || true
git apply "$HERE/prisma-tv.patch"
cp "$HERE/icon.jpg" resources/icon/icon.jpg

# The same prebuilt ffmpeg / mpv packages upstream builds with.
# (its server sometimes refuses for a while; the container already has them)
for TRY in 1 2 3; do dkp-pacman -Syu --noconfirm && break; sleep 20; done
BASE_URL="https://github.com/xfangfang/wiliwili/releases/download/v0.1.0/"
for PKG in switch-libass-0.17.1-1-any.pkg.tar.zst switch-ffmpeg-6.1-5-any.pkg.tar.zst \
           switch-libmpv-0.36.0-2-any.pkg.tar.zst; do
    curl -sSLO "${BASE_URL}${PKG}"
    dkp-pacman -U --noconfirm "${PKG}"
done

# Prisma TV: the video decoder of that ffmpeg closes the app when the stream
# changes (an ad starts, another channel) while pictures of the old decoder are
# still waiting: they read it after it is gone. The same source, with the fix,
# and only that file in the library is replaced.
FF="$WORK/ff"
FF_COMMIT=ff3429991ec1bac1d1b71215402e3d195162e125
FF_SCRIPTS=https://raw.githubusercontent.com/xfangfang/wiliwili/2183dd1/scripts/switch/ffmpeg
mkdir -p "$FF"
curl -sSfL "https://github.com/FFmpeg/FFmpeg/archive/$FF_COMMIT.tar.gz" | tar xz -C "$FF" --strip-components=1
(
    cd "$FF"
    for P in ffmpeg.patch network.patch; do curl -sSfL "$FF_SCRIPTS/$P" | patch -Np1 -s; done
    patch -Np1 < "$HERE/ffmpeg/frame-outlives-decoder.patch"
    set +u
    source /opt/devkitpro/switchvars.sh
    FLAGS='-D__SWITCH__ -D_GNU_SOURCE -O2 -march=armv8-a -mtune=cortex-a57 -mtp=soft -fPIC -ftls-model=local-exec'
    ./configure --prefix="$PORTLIBS_PREFIX" --enable-gpl --disable-shared --enable-static \
        --cross-prefix=aarch64-none-elf- --enable-cross-compile --arch=aarch64 --cpu=cortex-a57 \
        --target-os=horizon --enable-pic --extra-cflags="$FLAGS" --extra-cxxflags="$FLAGS" \
        --extra-ldflags="-fPIE -L${PORTLIBS_PREFIX}/lib -L${DEVKITPRO}/libnx/lib" \
        --disable-runtime-cpudetect --disable-programs --disable-debug --disable-doc --disable-autodetect \
        --enable-asm --enable-neon --disable-postproc --disable-avdevice --disable-encoders --disable-muxers \
        --enable-swscale --enable-swresample --enable-network --disable-protocols \
        --enable-protocol=file,http,tcp,udp,rtmp,hls,https,tls,ftp,rtp,crypto,httpproxy \
        --enable-zlib --enable-bzlib --enable-nvtegra --enable-version3 --enable-mbedtls >configure.txt \
        || { tail -n 30 configure.txt ffbuild/config.log; exit 1; }
    make libavcodec/nvtegra_decode.o
    LIB="$PORTLIBS_PREFIX/lib/libavcodec.a"
    aarch64-none-elf-ar t "$LIB" | grep -qx nvtegra_decode.o
    aarch64-none-elf-ar r "$LIB" libavcodec/nvtegra_decode.o
    aarch64-none-elf-nm "$LIB" 2>/dev/null | grep -c ff_nvtegra_wait_decode
)

cmake -B build -DCMAKE_BUILD_TYPE=Release -DPLATFORM_SWITCH=ON -DBUILTIN_NSP=OFF \
      -DBRLS_UNITY_BUILD=OFF -DANALYTICS=OFF -DM3U8_URL="$M3U8"
make -C build TsVitch.nro -j"$(nproc)"

mkdir -p "$HERE/out/switch/PrismaTV"
cp build/TsVitch.nro "$HERE/out/switch/PrismaTV/PrismaTV.nro"
# The linked program, to read a crash report with (addr2line).
mkdir -p "$HERE/out/symbols"
find build -name "TsVitch*.elf" -o -name "TsVitch" -type f | head -n 1 | xargs -I{} cp {} "$HERE/out/symbols/TsVitch.elf"
echo "Prisma TV built: $HERE/out/switch/PrismaTV/PrismaTV.nro"
