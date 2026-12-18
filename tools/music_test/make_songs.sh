#!/bin/bash
# Test songs for tools/music_test (Ronda 78): short tones with every kind of
# tag the menu reads, covers made here (gradients), nothing from anyone else.
#   bash tools/music_test/make_songs.sh <folder>
set -e
D=${1:-/tmp/music_test/sd}
rm -rf "$D"; mkdir -p "$D/Musica/Viaje" "$D/Musica/Noche" "$D/Musica/Sueltas"
F="ffmpeg -hide_banner -loglevel error -y"
cover() { $F -f lavfi -i "gradients=s=600x600:c0=$2:c1=$3:c2=$4:x0=0:y0=0:x1=600:y1=600:n=3:speed=0.00001" -frames:v 1 "$1"; }
cover /tmp/c1.png 0xff3b6b 0x7a2bff 0x1fd1ff
cover /tmp/c2.png 0xffb347 0xff5e3a 0x2b2b6b
cover /tmp/c3.png 0x28d17c 0x0b6e4f 0xf4e04d
tone() { $F -f lavfi -i "sine=frequency=$1:duration=$2" "${@:3}"; }
# ID3v2.3 (UTF-16 text), with a picture inside.
mp3() { # file seconds cover title artist album version
  tone 440 "$2" -i "$3" -map 0:a -map 1 -c:a libmp3lame -b:a 64k -c:v png -id3v2_version "$7" \
    -metadata title="$4" -metadata artist="$5" -metadata album="$6" -metadata:s:v comment="Cover (front)" "$1"; }
mp3 "$D/Musica/Viaje/01 primera.mp3" 9 /tmp/c1.png "Luces de la ciudad" "Aurora Boreal" "Viaje al norte" 3
mp3 "$D/Musica/Viaje/02 segunda.mp3" 7 /tmp/c1.png "Carretera vacía" "Aurora Boreal" "Viaje al norte" 3
mp3 "$D/Musica/Viaje/03 tercera.mp3" 8 /tmp/c1.png "Un título muy largo para ver cómo se desliza en la fila" "Aurora Boreal" "Viaje al norte" 4
mp3 "$D/Musica/Noche/a.mp3" 6 /tmp/c2.png "Medianoche" "Los Faros" "Ciudad dormida" 4
mp3 "$D/Musica/Noche/b.mp3" 6 /tmp/c2.png "Neón" "Los Faros" "Ciudad dormida" 3
# Only ID3v1 (no picture): the artist and album from the end of the file.
tone 330 5 -c:a libmp3lame -b:a 64k -id3v2_version 0 -write_id3v1 0 "$D/Musica/Sueltas/vieja.mp3"
python3 -c "
import sys
f=lambda s: s.encode('latin-1').ljust(30, b'\0')
open(sys.argv[1],'ab').write(b'TAG'+f('Vieja escuela')+f('Cinta')+f('Casete')+b'1999'+b'\0'*30+b'\xff')" "$D/Musica/Sueltas/vieja.mp3"
# OGG Vorbis and Opus with comments.
tone 550 5 -c:a libvorbis -metadata title="Brisa" -metadata artist="Marea Alta" -metadata album="Costa" "$D/Musica/Sueltas/brisa.ogg"
tone 660 5 -c:a libopus -metadata title="Ola" -metadata ARTIST="Marea Alta" -metadata album="Costa" "$D/Musica/Sueltas/ola.opus"
# No tags at all: file name and folder, as before.
tone 220 4 -c:a libmp3lame -b:a 64k -id3v2_version 0 -write_id3v1 0 "$D/Musica/sin etiquetas.mp3"
# A picture beside the file (cover.jpg style, here PNG named like the song).
tone 250 4 -c:a libmp3lame -b:a 64k -id3v2_version 3 -metadata artist="Los Faros" "$D/Musica/Noche/c.mp3"
cp /tmp/c3.png "$D/Musica/Noche/c.png"
ls -R "$D"
