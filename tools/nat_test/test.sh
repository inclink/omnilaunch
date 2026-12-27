#!/bin/bash
# The measure of the NAT type (core/NatProbe.cpp) on the PC, with invented servers and routers.
#   bash tools/nat_test/test.sh
set -e
cd "$(dirname "$0")/../.."
OUT=$(mktemp -d)
g++ -std=gnu++20 -O1 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -Itools/localsend_test/stubs -Iprojects/menu/src tools/nat_test/main.cpp projects/menu/src/core/NatProbe.cpp -lpthread -o "$OUT/nat"
"$OUT/nat"; rm -rf "$OUT"
