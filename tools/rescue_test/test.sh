#!/bin/bash
# Starting without Prisma HOME (5.5): the renames on FAT32 and exFAT images, the two
# programs in an emulator, and what the menu writes for Hekate.
#   bash tools/rescue_test/test.sh      (apt: dosfstools exfatprogs gcc-arm-none-eabi; pip: unicorn pillow)
set -e
cd "$(dirname "$0")/../.."
OUT=/tmp/rescue_test; mkdir -p "$OUT"; export WORK=/tmp/prisma-rescue
bash projects/rescue/build.sh > "$OUT/build.txt" 2>&1 || { tail -20 "$OUT/build.txt"; exit 1; }
F=(-g -w -O1 -include stdint.h "-DFFCFG_INC=\"$WORK/bootloader/libs/fatfs/ffconf.h\"" "-DGFX_INC=<stdio.h>" "-I$WORK/bdk" -Iprojects/rescue)
for c in projects/rescue/toggle.c "$WORK"/bdk/libs/fatfs/{ff,ffsystem,ffunicode}.c; do gcc "${F[@]}" -c "$c" -o "$OUT/$(basename "$c").o"; done
g++ -std=gnu++20 -fpermissive "${F[@]}" tools/rescue_test/toggle.cpp "$OUT"/*.c.o -o "$OUT/toggle"
for i in fat32 exfat; do truncate -s 0 "$OUT/$i.img"; truncate -s 300M "$OUT/$i.img"; done
mkfs.vfat -F 32 "$OUT/fat32.img" >/dev/null; mkfs.exfat "$OUT/exfat.img" >/dev/null
"$OUT/toggle" "$OUT/fat32.img" FAT32; "$OUT/toggle" "$OUT/exfat.img" exFAT
g++ -std=gnu++20 -Wall -Wextra -g -fsanitize=address,undefined -Iprojects/menu/src tools/rescue_test/setup.cpp projects/menu/src/core/HekateSetup.cpp -o "$OUT/setup"
"$OUT/setup" "$(mktemp -d /tmp/rescue_card.XXXXXX)" projects/rescue/out
python3 tools/rescue_test/run.py "$WORK/build" "$OUT"
