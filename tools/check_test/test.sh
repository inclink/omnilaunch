#!/bin/bash
# What the console has (core/SystemCheck) and which emulator a ROM asks for, on the PC.
#   bash tools/check_test/test.sh
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/check_test}; mkdir -p "$OUT"
g++ -std=gnu++20 -Wall -Wextra -g -fsanitize=address,undefined -Iprojects/menu/src tools/check_test/main.cpp projects/menu/src/core/SystemCheck.cpp -o "$OUT/check"
"$OUT/check" "$OUT/card"
