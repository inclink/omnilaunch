#!/bin/bash
# The real Report.cpp on a made-up card: what goes in, what never does, and what
# it says is wrong.   bash tools/report_test/test.sh
set -e
cd "$(dirname "$0")/../.."
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -Iprojects/menu/src tools/report_test/main.cpp projects/menu/src/core/Report.cpp -lz -o "$W/t"
C="$W/sd/config/OmniLaunch"; mkdir -p "$C/share" "$C/cart_install" "$W/sd/atmosphere/crash_reports"; NOW=$(date +%s); D=$(date '+%Y-%m-%d %H:%M'); OLD=$(date -d '-20 days' '+%Y-%m-%d %H:%M')
echo "[$D:01.1] todo bien" > "$C/menu.log"
"$W/t" "$W/sd" $NOW | tee "$W/o"; [ "$(wc -l < "$W/o")" = 1 ]; echo "nothing wrong: nothing said"
{ echo "[$OLD:01.1] [gpu-diag] no picture slots left: old"; for i in 1 2 3; do echo "[$D:0$i.1] [gpu-diag] image budget full: 1 + 2 > 3 KB"; done; echo "[$D:05.1] key=abcdef0123456789abcdef end"; } > "$C/menu-2026-12-23_10-00-00-000.log"
{ echo "[$D:01.1] [share] start rc=0x0 pid=99"; echo "[$D:01.1] [share] start rc=0xD201 pid=0"; } > "$C/daemon-2026-12-23_10-00-00-000.log"
for i in 1 2 3 4 5; do echo viejo$i > "$C/daemon-2026-12-1${i}_10-00-00-000.log"; done
echo '{"steamGridDbApiKey":"abcdef0123456789abcdef"}' > "$C/config.json"; echo secreto > "$C/share/pair.bin"; echo 1234 > "$C/lock_pin"; echo "peer 187.190.12.34:5000 house 192.168.1.77 v 1.2.3 fw 20.1.0 x 999.1.1.1" > "$C/share/log.txt"
echo c > "$W/sd/atmosphere/crash_reports/0$((NOW-3600))_0100000000001e01.log"; echo c > "$W/sd/atmosphere/crash_reports/0$((NOW-7200))_0100000000010000.log"; echo c > "$W/sd/atmosphere/crash_reports/0$((NOW-3000000))_010000000000100d.log"
mkdir -p "$W/sd/atmosphere/fatal_errors"; { printf 'AFE2\0\0\0\0'; head -c 1200 /dev/zero; echo memoria; } > "$W/sd/atmosphere/fatal_errors/report_00000000deadbeef.bin"
head -c 3000000 /dev/urandom | base64 > "$C/perf.log"
"$W/t" "$W/sd" $((NOW+1)) x | tee "$W/o"
for t in "Queda poco espacio" "memoria de imágenes se llenó (3 veces)" "no pudo iniciar (1 vez)" "envío entre consolas) (1 vez)" "juego o app 0100000000010000" "La consola entera se detuvo"; do grep -qF "$t" "$W/o" || { echo "FAILED: $t"; exit 1; }; done
! grep -q "Demasiadas\|(menú)" "$W/o"
python3 - "$W/sd/Prisma HOME/Reportes" <<'P'
import sys,glob,zipfile
z=zipfile.ZipFile(sorted(glob.glob(sys.argv[1]+'/*.zip'))[-1]); assert z.testzip() is None; n=z.namelist(); print(*n, sep='\n')
all_=b''.join(z.read(x) for x in n); assert b'abcdef0123456789abcdef' not in all_ and b'key=*** end' in all_ and b'secreto' not in all_
assert not [x for x in n if 'config.json' in x or 'pair' in x or 'pin' in x]; assert len([x for x in n if x.startswith('daemon-')])==3; assert z.read('share/log.txt')==b'peer 187.190.*.*:5000 house 192.168.1.77 v 1.2.3 fw 20.1.0 x 999.1.1.1\n', z.read('share/log.txt')
assert b'32454641' in z.read('fatal_errors/report_00000000deadbeef.txt') and b'memoria\n' not in z.read('fatal_errors/report_00000000deadbeef.txt'); assert z.getinfo('perf.log').file_size<=1536*1024; print(z.read('RESUMEN.txt').decode())
P
for i in 2 3 4 5 6 7; do "$W/t" "$W/sd" $((NOW+i)) > /dev/null; done; [ "$(ls "$W/sd/Prisma HOME/Reportes" | wc -l)" = 5 ]; echo "REPORT OK"
