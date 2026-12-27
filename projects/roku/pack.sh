#!/bin/bash
# The channel as the file a Roku takes in its developer page.
#   bash projects/roku/pack.sh <where.zip>
set -e
OUT="$(realpath -m "$1")"; cd "$(dirname "$0")/channel"
rm -f "$OUT"; zip -qr -X "$OUT" manifest source images; ls -la "$OUT"
