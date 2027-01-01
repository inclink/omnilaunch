#!/bin/bash
# The updates with an access code, on the PC: the service (worker.js) with a
# made-up GitHub, and the real core/UpdateSource.cpp.   bash tools/updates_test/test.sh
# Needs node 18 or later and: apt install libcurl4-openssl-dev nlohmann-json3-dev
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/updates_test}; mkdir -p "$OUT"; PORT=${PORT:-8898}; rm -f "$OUT/code.txt"
node tools/update_server/test.mjs
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Iprojects/menu/src -o "$OUT/updates" tools/updates_test/main.cpp projects/menu/src/core/UpdateSource.cpp -lcurl
node tools/update_server/fake.mjs "$PORT" > "$OUT/service.log" 2>&1 & N=$!
trap 'kill $N' EXIT
for i in $(seq 50); do grep -q ready "$OUT/service.log" && break; sleep 0.1; done
"$OUT/updates" "http://127.0.0.1:$PORT" "$OUT/code.txt"
