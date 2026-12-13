#!/bin/bash
# Compile every menu .cpp to an object on the host (headers from libnx/deko3d),
# then report project symbols that are used but defined nowhere.
# Usage: hostcheck.sh [files...]   (no args = all)
cd /home/claude/omnilaunch
OUT=/home/claude/hostobj; mkdir -p $OUT
F="-std=gnu++20 -c -O0 -w -fpermissive -frtti -fexceptions -D__SWITCH__ -DSWITCHU_MENU -DNXUI_BACKEND_DEKO3D -DSWITCHU_HAS_VIDEO=1 -DSWITCHU_HAS_NVTEGRA=1 -include /home/claude/gen/defs.h -Iprojects/common/include -Iprojects/menu/src -I/home/claude/gen -Ilib/haze/include -I/home/claude/atmo/libvapours/include -I/home/claude/libnx/nx/include -I/home/claude/deko3d/include -I/home/claude/espeak-ng/src/include -idirafter /home/claude/stubs -idirafter lib/nxui/include -idirafter lib/nxui/include/nxui/third_party/stb -idirafter /usr/include -idirafter /usr/include/x86_64-linux-gnu"
if [ $# -gt 0 ]; then FILES="$@"; else FILES=$(find projects/menu/src -name '*.cpp'); fi
rm -f $OUT/errors.txt
echo "$FILES" | tr ' ' '\n' | grep . | xargs -P 4 -I{} sh -c 'o='"$OUT"'/$(echo {} | tr / _).o; aarch64-linux-gnu-g++ '"$F"' {} -o $o 2> $o.err || { echo "### {}" >> '"$OUT"'/errors.txt; grep -m5 "error" $o.err >> '"$OUT"'/errors.txt; }'
if [ -s $OUT/errors.txt ]; then echo "COMPILE ERRORS:"; cat $OUT/errors.txt; else echo "compile: OK"; fi
