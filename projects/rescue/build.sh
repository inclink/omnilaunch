#!/bin/bash
# "CFW sin Prisma HOME" and "Volver a Prisma HOME" (5.5): the two programs Hekate
# opens for them. Made from Hekate's own start-up code (CTCaer/hekate, GPL-2.0),
# so they are GPL-2.0 and separate from the menu: see THIRD_PARTY_NOTICES.md.
#   bash projects/rescue/build.sh          -> projects/rescue/out/prisma-off.bin, prisma-on.bin
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-/tmp/prisma-rescue}"
COMMIT=9bd664520bfb9a82c49924168b3120cf83678780
command -v arm-none-eabi-gcc >/dev/null || { apt-get update -qq; apt-get install -y -qq gcc-arm-none-eabi make git; }
if [ ! -d "$WORK/.git" ]; then
  git init -q "$WORK"
  git -C "$WORK" fetch -q --depth 1 https://github.com/CTCaer/hekate "$COMMIT"
fi
git -C "$WORK" checkout -q -f "$COMMIT"
cp "$HERE/main.c" "$HERE/toggle.c" "$HERE/toggle.h" "$WORK/bootloader/"
mkdir -p "$HERE/out"
for on in 0 1; do
  rm -rf "${WORK:?}/build/prisma$on"
  make -s -C "$WORK" -f "$HERE/Makefile" -j"$(nproc)" ON=$on "build/prisma$on/prisma.bin"
  elf="$WORK/build/prisma$on/prisma.elf"
  # Where opening Hekate expects them: a different layout would not start.
  arm-none-eabi-nm "$elf" | grep -q '^40008094 . b_cfg$'
  arm-none-eabi-nm "$elf" | grep -q '^40008118 . ipl_ver$'
  end=$((0x$(arm-none-eabi-nm "$elf" | sed -n 's/^\([0-9a-f]*\) . __bss_end$/\1/p')))
  [ "$end" -lt $((0x40028000)) ] || { echo "too big"; exit 1; }
  name=$([ $on = 1 ] && echo on || echo off)
  cp "$WORK/build/prisma$on/prisma.bin" "$HERE/out/prisma-$name.bin"
  printf 'PRISMFIN' >> "$HERE/out/prisma-$name.bin" # the menu looks for it: the whole file is there
done
ls -l "$HERE/out"
