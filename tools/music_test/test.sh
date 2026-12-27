#!/bin/bash
# The real Music app (Ronda 78: CardsMusicSheet.cpp, SongLibrary.cpp,
# SongInfo.cpp) on the PC: checks the tags of test songs and draws each screen.
#   bash tools/music_test/test.sh [folder for the pictures]
# Needs ffmpeg (with libmp3lame, libvorbis, libopus), cairo and nlohmann/json.
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/music_test}; mkdir -p "$OUT" ~/.fonts; cp romfs/fonts/DejaVuSans.ttf ~/.fonts/; fc-cache -f >/dev/null 2>&1 || true
rm -rf "$OUT/cache"
bash tools/music_test/make_songs.sh "$OUT/sd" >/dev/null
g++ -std=gnu++20 -O2 -g -fsanitize=address,undefined -w "-DPRISMA_SONG_CACHE=\"$OUT/cache\"" -Itools/music_test/stubs -Iprojects/menu/src -idirafter lib/nxui/include \
  $(pkg-config --cflags cairo) tools/music_test/main.cpp projects/menu/src/cards/CardsMusic{Sheet,Input,Draw}.cpp projects/menu/src/cards/Cards{Synthwave,NeonWaves,NeonCity}.cpp projects/menu/src/cards/SongLibrary.cpp \
  projects/menu/src/core/SongInfo.cpp -o "$OUT/music" $(pkg-config --libs cairo) -pthread
ASAN_OPTIONS=detect_leaks=0 "$OUT/music" "$OUT"
