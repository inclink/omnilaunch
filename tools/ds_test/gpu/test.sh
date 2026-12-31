#!/bin/bash
# The resolution of Prisma DS on the PC: its two real renderers and their shaders on
# Mesa's software OpenGL. Pictures in /tmp/ds_gpu.
#   bash tools/ds_test/gpu/test.sh <melonDS with the patch>
# Needs: apt-get install libsimde-dev libegl-dev libepoxy-dev libegl-mesa0 libgl1-mesa-dri
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"; M="$(realpath "$1")"; W=/tmp/ds_gpu; mkdir -p $W/o $W/shaders $W/pictures
echo "#define MELONDS_VERSION \"x\"" > $W/version.h
python3 "$HERE/shaders.py" "$M" $W/shaders
G="$M/src/frontend/switch/Gfx.cpp"
grep -E '^constexpr u32 ShaderPlaces' "$G" > $W/places.inc || true
sed -n '/^    TextureHeap.emplace/p;/^    ShaderCodeHeap.emplace/,/;/p;/^    DataHeap.emplace/p' "$G" > $W/heaps.inc
F="-std=c++17 -O1 -g -w -fpermissive -DinVertex=input -DDEKOGPU_ENABLED -include $W/version.h -I$W -I$HERE/stubs -I$M/src -I$M/src/frontend -I$M/src/frontend/switch"
S="$(cd "$M/src"; ls ARCodeFile.cpp AREngine.cpp ARM.cpp ARMInterpreter*.cpp Config.cpp CP15.cpp CRC32.cpp DMA.cpp DSi*.cpp GBACart.cpp GPU.cpp GPU2D.cpp GPU2D_Soft.cpp GPU2D_Deko.cpp GPU3D.cpp GPU3D_Transform.cpp GPU3D_Soft.cpp GPU3D_Deko.cpp NDS.cpp NDSCart*.cpp PrismaZip.cpp RTC.cpp Savestate.cpp SPI.cpp SPU.cpp Wifi*.cpp) frontend/Util_ROM.cpp frontend/Util_Audio.cpp frontend/switch/UploadBuffer.cpp frontend/switch/GpuMemHeap.cpp"
for d in $(cd "$M/src"; find teakra/src fatfs -name '*.c*' 2>/dev/null | grep -v -E 'test|_c.cpp|main.cpp|makedsp|disassembler_c'); do S="$S $d"; done
for f in $S; do o=$W/o/$(echo $f | tr / _).o; [ $o -nt $M/src/$f ] && [ $o -nt $M/src/GPU3D_Deko.h ] && [ $o -nt $M/src/GPU2D_Deko.h ] && [ $o -nt $HERE/stubs/deko3d.hpp ] && continue
  case $f in *.c) echo "gcc -O1 -w -I$M/src -c $M/src/$f -o $o";; *) echo "g++ $F -I$M/src/teakra/include -I$M/src/teakra/src -c $M/src/$f -o $o";; esac; done | xargs -P "$(nproc)" -I{} sh -c "{}"
gcc -O1 -w -c $M/src/tiny-AES-c/aes.c -o $W/o/aes.o; gcc -O1 -w -c $M/src/xxhash/xxhash.c -o $W/o/xxhash.o
g++ $F -c "$HERE/fake.cpp" -o $W/o/zfake.o; g++ $F -c "$HERE/scene.cpp" -o $W/o/zscene.o
g++ $W/o/*.o -o $W/scene -lEGL -lepoxy -lz -lpthread
cd $W && LIBGL_ALWAYS_SOFTWARE=1 ./scene $W/shaders $W/pictures
