#!/bin/bash
# Playing online, on the PC: the real core/OnlineRooms.cpp, and with "real" two
# real RetroArch (1.17 or later) that meet through a stand-in lobby and relay.
#   bash tools/online_test/test.sh [folder] [real|near]
# "near": the same two, on the same network, without lobby or relay (2.5).
# "real" needs: apt install xvfb dbus retroarch libretro-genesisplusgx, and root (it
# points lobby.libretro.com to this PC in /etc/hosts and takes port 80).
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/online_test}; mkdir -p "$OUT"; T=$OUT/online
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -Wall -Iprojects/menu/src -o "$T" tools/online_test/main.cpp projects/menu/src/core/OnlineRooms.cpp projects/menu/src/core/Friends.cpp
"$T" check
[ "$2" = real ] || [ "$2" = near ] || exit 0
CORE=$(ls /usr/lib/*/libretro/genesis_plus_gx_libretro.so)
# A cartridge of our own: it only counts, and has saved memory.
python3 - "$OUT/Prueba (USA).md" <<'P'
import struct,sys
r=bytearray(b'\x4e\x71'*65536)
r[0:8]=struct.pack('>II',0xFFFE00,0x200)
r[8:0x100]=struct.pack('>I',0x300)*62
r[0x100:0x200]=(b'SEGA MEGA DRIVE '.ljust(0xB0)+b'RA\xf8\x20'+struct.pack('>II',0x200001,0x203fff)).ljust(0x100)
code=bytes.fromhex('5279 00ff0000 60f8')  # addq.w #1,$ff0000 ; bra
r[0x200:0x200+len(code)]=code
r[0x300:0x302]=b'\x4e\x73'
open(sys.argv[1],'wb').write(r)
P
ROM="$OUT/Prueba (USA).md"; cp "$ROM" "$OUT/Prueba (Europe).md"
ra() { # who, settings, rom, options
  mkdir -p "$OUT/$1"
  printf 'video_driver = "null"\naudio_driver = "null"\ninput_driver = "null"\nmenu_driver = "null"\nsavefile_directory = "%s"\nsavestate_directory = "%s"\nconfig_save_on_exit = "true"\npause_nonactive = "false"\n' "$OUT/$1" "$OUT/$1" > "$OUT/$1/retroarch.cfg"
  HOME="$OUT/$1" exec dbus-run-session -- xvfb-run -a retroarch -v -c "$OUT/$1/retroarch.cfg" -L "$CORE" --appendconfig "$2" $4 "$3"
}
if [ "$2" = near ]; then
  ME=${ADDRESS:-$(hostname -I | awk "{print \$1}")}; trap 'kill $H $J 2>/dev/null || true' EXIT
  A=$("$T" hostnear "$OUT/host.cfg" "Martin #K7Q2"); (ra host "$OUT/host.cfg" "$ROM" "$A" > "$OUT/host.log" 2>&1) & H=$!
  sleep 6
  python3 - "$ME" "$OUT/answer" <<'P'
import socket,sys
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.settimeout(3); s.sendto(b'RANQ',(sys.argv[1],55435))
open(sys.argv[2],'wb').write(s.recvfrom(2000)[0])
P
  A=$("$T" joinnear "$OUT/join.cfg" "Ana #ABCD" "$OUT/answer" "$ME"); echo "$A"
  (ra join "$OUT/join.cfg" "$OUT/Prueba (Europe).md" "$A" > "$OUT/join.log" 2>&1) & J=$!
  sleep 8; pkill -INT -x retroarch; sleep 2
  echo "--- host"; grep -iE "netplay|discovery" "$OUT/host.log"; echo "--- guest"; grep -iE "netplay" "$OUT/join.log"
  exit 0
fi
cp /etc/hosts "$OUT/hosts"; echo "127.0.0.1 lobby.libretro.com" >> /etc/hosts
unset http_proxy https_proxy HTTP_PROXY HTTPS_PROXY all_proxy ALL_PROXY
python3 tools/online_test/lobby.py > "$OUT/lobby.log" 2>&1 & L=$!
trap 'kill $L $H $J 2>/dev/null || true; cat "$OUT/hosts" > /etc/hosts' EXIT
sleep 1
A=$("$T" host "$OUT/host.cfg" Martin "${CODE-}"); (ra host "$OUT/host.cfg" "$ROM" "$A" > "$OUT/host.log" 2>&1) & H=$!
for i in $(seq 40); do sleep 0.5; curl -s http://lobby.libretro.com/list > "$OUT/list.json"; grep -q username "$OUT/list.json" && break; done
cat "$OUT/list.json"; echo
A=$("$T" join "$OUT/join.cfg" Hermano "$OUT/list.json" "sdmc:/roms/genesis/Prueba (Europe).md"); echo "$A"
(ra join "$OUT/join.cfg" "$OUT/Prueba (Europe).md" "$A" > "$OUT/join.log" 2>&1) & J=$!
sleep 8
pkill -INT -x retroarch; sleep 2
echo "--- host"; grep -iE "netplay|tunnel" "$OUT/host.log"; echo "--- guest"; grep -iE "netplay|tunnel|sram" "$OUT/join.log"; cat "$OUT/lobby.log"
echo "--- files"; ls "$OUT/host" "$OUT/join"; grep -hE "^netplay_(nickname|password)" "$OUT/host/retroarch.cfg" "$OUT/join/retroarch.cfg" || echo "nothing kept in RetroArch's settings"
