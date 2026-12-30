#!/bin/bash
# Putting Xenosphere in (core/Xenosphere), on the PC with the real package3 files.
#   python3 tools/xenosphere_test/numbers.py /tmp/xeno 1.12.2 1.12.1 1.11.2      (once)
#   bash tools/xenosphere_test/test.sh /tmp/xeno [package3 with the USB module]
set -e
cd "$(dirname "$0")/../.."
OUT=/tmp/xenosphere_test; mkdir -p "$OUT"
g++ -std=gnu++20 -O1 -g -Wall -Wextra -Wno-deprecated-declarations -fsanitize=address,undefined -Itools/xenosphere_test/stub -Iprojects/common/include -Iprojects/menu/src \
  tools/xenosphere_test/main.cpp projects/menu/src/core/Xenosphere.cpp projects/menu/src/core/SystemCheck.cpp -o "$OUT/t" -lcrypto
"$OUT/t" "$1" "$OUT/card" ${2:+"$2"} > "$OUT/log.txt" || { grep '!!' "$OUT/log.txt"; exit 1; }
tail -1 "$OUT/log.txt"
