#!/bin/bash
# Checks on a computer that Prisma builds the very package3 of the Python tools.
#   test.sh EXPECTED.package3 BASE.package3...      (from make_package.py / swap_module.py)
set -e
cd "$(dirname "$0")/../.."
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -Iprojects/common/include tools/usbmodule/test.cpp -o "$out/t" -lcrypto
want=$1; shift
"$out/t" romfs/usbmodule/loader.kip romfs/usbmodule/ams_mitm.kip "$want" "$@"
