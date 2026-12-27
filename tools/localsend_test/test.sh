#!/bin/bash
# The console's LocalSend sender (certificate, TLS, upload) against the real
# LocalSend: its own command-line app, built from github.com/localsend/localsend
# with `cargo build -p localsend-cli`.
#   bash tools/localsend_test/test.sh <path of localsend-cli>
# Without the path, only against old_pc.py (LocalSend 1.17 and before).
# Needs libmbedtls-dev 2.28, as the Switch's, and nlohmann-json3-dev.
set -e
CLI=${1:+$(realpath "$1")}; cd "$(dirname "$0")/../.."
OUT=$(mktemp -d); S=projects/menu/src/localsend
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra "-DPRISMA_LOCALSEND_ID=\"$OUT/id.pem\"" -Itools/localsend_test/stubs -Iprojects/menu/src \
  tools/localsend_test/main.cpp $S/LocalSendSender.cpp $S/LocalSendLink.cpp $S/LocalSendIdentity.cpp -o "$OUT/send" -lmbedtls -lmbedx509 -lmbedcrypto -lpthread
python3 tools/localsend_test/old_pc.py "$OUT"
[ -z "$CLI" ] || python3 tools/localsend_test/run.py "$CLI" "$OUT"
rm -rf "$OUT"
