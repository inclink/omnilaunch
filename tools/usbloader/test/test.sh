#!/bin/bash
# Builds the module's own code that writes to drives (FatFs, usbl_game_writer,
# usbl_usb_file_storage, usbl_disk_io) and tries it on image files.
#   bash test.sh FOLDER [fast]      USB Loader NX v1.4.0 with prisma-modulo.patch applied
# Needs exfatprogs and dosfstools for the images and for fsck.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); src=$(cd "$1" && pwd)/src/ams_mitm/usbl
w=$(mktemp -d); trap 'rm -rf "$w"' EXIT
mkdir "$w/s"; cp -r "$src"/{fatfs,storage,usbl_disk_io.cpp,usbl_disk_io.hpp,usbl_results.hpp} "$w/s/"; mkdir "$w/s/usb"
cp "$here/device.hpp" "$w/s/usb/usb_mass_storage_device.hpp"
cat > "$w/s/usbl_log.hpp" <<'X'
#pragma once
namespace ams::mitm::usbl { inline void Log(const char *, ...) {} }
X
cat > "$w/s/usbl_perf.hpp" <<'X'
#pragma once
#include <stratosphere.hpp>
namespace ams::mitm::usbl::perf { enum class Layer { Disk, File }; inline void Record(Layer, size_t, TimeSpan, TimeSpan = {}) {} }
X
san="-fsanitize=address,undefined -fno-sanitize=alignment"
for c in ff ffunicode; do gcc -g -O1 $san -c "$w/s/fatfs/$c.c" -o "$w/$c.o"; done
g++ -std=gnu++20 -g -O1 $san -Wall -Wno-format-truncation -I"$here" -I"$w/s" "$here/test.cpp" "$w"/s/usbl_disk_io.cpp \
    "$w"/s/storage/usbl_{game_writer,usb_file_storage,volume}.cpp "$w"/*.o -o "$w/test"
part() { # the only volume of an image, as a file of its own
    local at; at=$(python3 - "$1" "$2" <<'X'
import struct,sys
f=open(sys.argv[1],'rb'); ss=int(sys.argv[2]); m=f.read(512)
if m[0x1c2]==0xee:
    f.seek(2*ss); e=f.read(128); print(struct.unpack('<Q',e[32:40])[0])
else: print(struct.unpack('<I',m[0x1c6:0x1ca])[0])
X
); dd if="$1" of="$3" bs="$2" skip="$at" conv=sparse status=none; }
echo "== formatted by the module"
for ss in 512 4096; do
    truncate -s 300M "$w/i"; "$w/test" "$w/i" $ss format
    part "$w/i" $ss "$w/p"; [ $ss = 512 ] && fsck.exfat -n "$w/p" | tail -2; rm "$w/i" "$w/p"
done
[ "${2:-}" = fast ] || echo "== large drives (sparse), only formatted"
for g in $([ "${2:-}" = fast ] || echo 60 500 2000); do
    truncate -s ${g}G "$w/i"; "$w/test" "$w/i" 512 format only
    [ $g -lt 1000 ] && { part "$w/i" 512 "$w/p"; fsck.exfat -n "$w/p" | tail -1; rm "$w/p"; }
    command -v sgdisk >/dev/null && [ $g -gt 130 ] && sgdisk -v "$w/i" | tail -2; rm "$w/i"
done
echo "== made elsewhere"
truncate -s 300M "$w/i"; mkfs.exfat -q "$w/i" >/dev/null; "$w/test" "$w/i" 512 use; fsck.exfat -n "$w/i" | tail -1
rm "$w/i"; truncate -s 300M "$w/i"; mkfs.fat -F 32 "$w/i" >/dev/null; "$w/test" "$w/i" 512 use; fsck.fat -n "$w/i" | tail -8
truncate -s 300M "$w/j"; "$w/test" "$w/j" 512 format-fail
