#!/bin/bash
# The music of each place of the menu (3.0) on the PC: the real HomeAudio and
# AudioManager with SDL_mixer and no speaker.
#   bash tools/places_test/test.sh
# Twice: with the songs in memory and, as those too long for it, from the card.
# Needs ffmpeg, SDL2, SDL2_mixer and nlohmann/json.
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; cd "$T"
M="sdmc:/Prisma HOME"; mkdir -p "$M/Musica de fondo" "$M/Musica por apartado" "$M/Musica" sdmc:/switch/OmniLaunch/sounds/wiiu/music
tone() { ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=$1:duration=$2" -af volume=4 -ar 44100 -ac 2 "./$3"; }
tone 300 40 "$M/Musica de fondo/menu.mp3"; tone 450 40 "$M/Musica de fondo/otra.mp3"; tone 600 5 "$M/Musica por apartado/AJUSTES.mp3"
tone 900 30 "$M/Musica por apartado/PlayStation.ogg"; tone 1200 9 "$M/Musica por apartado/Biblioteca.wav"; tone 1500 60 "$M/Musica/mia.mp3"
mkdir -p sdmc:/config/OmniLaunch
ffmpeg -loglevel error -y -f lavfi -i "sine=frequency=1700:duration=30" -f lavfi -i "sine=frequency=700:duration=30" -filter_complex "[0][1]concat=n=2:v=0:a=1,volume=4" -ar 44100 -ac 2 "./$M/Musica/corte.wav"
ffmpeg -loglevel error -y -i "./$M/Musica/corte.wav" -b:a 192k "./$M/Musica/z-cbr.mp3"; ffmpeg -loglevel error -y -i "./$M/Musica/corte.wav" -q:a 4 "./$M/Musica/z-vbr.mp3"; ffmpeg -loglevel error -y -i "./$M/Musica/corte.wav" "./$M/Musica/z-corte.ogg"; rm "./$M/Musica/corte.wav"
head -c 5000 /dev/urandom > "$M/Musica por apartado/Galeria.mp3"
for LIMIT in 16777216 2000; do echo "== songs up to $LIMIT bytes in memory"; rm -f sdmc:/config/OmniLaunch/*
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -w -DPRISMA_SONG_IN_MEMORY=$LIMIT -I"$R/tools/places_test/stubs" -I"$R/projects/menu/src" -I"$R/projects/common/include" -idirafter "$R/lib/nxui/include" \
  "$R/tools/places_test/main.cpp" "$R"/projects/menu/src/home/{HomeAudio,HomePlaceMusic}.cpp "$R"/projects/menu/src/core/{AudioManager,PrismaFolder}.cpp -o places -lSDL2_mixer -lSDL2 -pthread
SDL_AUDIODRIVER=dummy ASAN_OPTIONS=detect_leaks=0 ./places
done
