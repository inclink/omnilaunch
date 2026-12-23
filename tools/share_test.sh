#!/bin/bash
# Runs the link between the two consoles (projects/share) on this PC.
set -e
cd "$(dirname "$0")/.."
OUT=$(mktemp -d)
g++ -std=gnu++20 -O2 -Wall -Wextra -Wno-deprecated-declarations -fsanitize=address,undefined -Iprojects/share/src \
    projects/share/test/link_test.cpp projects/share/src/Link.cpp -lcrypto -lpthread -o "$OUT/t"
"$OUT/t"
g++ -std=gnu++20 -O2 -Wall -Wextra -Wno-deprecated-declarations -fsanitize=address,undefined -Iprojects/share/src \
    projects/share/test/transfer_test.cpp projects/share/src/{Link,Transfer,CardThread,Files}.cpp -lcrypto -lpthread -o "$OUT/x"
"$OUT/x"
rm -rf "$OUT"
