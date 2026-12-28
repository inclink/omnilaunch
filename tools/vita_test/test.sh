#!/bin/bash
# PS Vita games (4.2): what Prisma finds in Vista's folders and how it tells Vista
# what to open, on the PC. The packages are made up here.
#   bash tools/vita_test/test.sh [folder]
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-/tmp/vita_test}; rm -rf "$OUT"; mkdir -p "$OUT"
python3 - "$OUT/vista" <<'EOF'
import os, struct, sys, zipfile, random
root = sys.argv[1]
def w(p, b):
    p = os.path.join(root, p); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(b)
def sfo(**kv):
    keys, data, idx = b'', b'', b''
    for k, v in sorted(kv.items()):
        v = v.encode() + b'\0'
        idx += struct.pack('<HHIII', len(keys), 0x0204, len(v), len(v), len(data)); keys += k.encode() + b'\0'; data += v
    keys += b'\0' * (-len(keys) % 4); a = 20 + len(idx); b = a + len(keys)
    return b'\0PSF' + struct.pack('<IIII', 0x101, a, b, len(kv)) + idx + keys + data
png = b'\x89PNG\r\n\x1a\n' + bytes(random.Random(1).randbytes(3000))
def vpk(p, s, how=zipfile.ZIP_DEFLATED, extra=()):
    p = os.path.join(root, p); os.makedirs(os.path.dirname(p), exist_ok=True)
    with zipfile.ZipFile(p, 'w', how) as z:
        z.writestr('eboot.bin', b'x' * 5000); z.writestr('sce_sys/param.sfo', s); z.writestr('sce_sys/icon0.png', png)
        for n in extra: z.writestr(n, b'1')
def pkg(p, tid, s):
    head = bytearray(0x100); head[0:4] = b'\x7fPKG'; struct.pack_into('>II', head, 8, 0x280, 2)
    cid = ('EP0000-%s_00-0000000000000000' % tid).encode(); head[0x30:0x30 + len(cid)] = cid
    meta = struct.pack('>III', 2, 4, 0x15) + struct.pack('>IIII', 14, 8, 0x400, len(s))
    w(p, bytes(head).ljust(0x280, b'\0') + meta.ljust(0x180, b'\0') + s)
vpk('install/puerto.vpk', sfo(TITLE='Puerto\nHomebrew', TITLE_ID='PORT00001', CATEGORY='gd'))
vpk('install/Homebrew/stored.zip', sfo(TITLE='Sin comprimir', TITLE_ID='STOR00001', CATEGORY='gda'), zipfile.ZIP_STORED)
with zipfile.ZipFile(os.path.join(root, 'install/fotos.zip'), 'w') as z: z.writestr('a.txt', 'no')
pkg('install/Games/Uno/juego.pkg', 'PCSE00111', sfo(TITLE='Juego Pkg', TITLE_ID='PCSE00111', CATEGORY='gd'))
w('install/Games/Uno/work.bin', b'\0' * 512)
pkg('install/Games/Uno/update.pkg', 'PCSE00111', sfo(TITLE='Actualización', TITLE_ID='PCSE00111', CATEGORY='gp'))
pkg('install/solo.pkg', 'PCSE00222', sfo(TITLE='Juego Solo', TITLE_ID='PCSE00222', CATEGORY='gd'))
pkg('install/ps3.pkg', 'BLES00222', sfo(TITLE='Otra consola', TITLE_ID='BLES00222', CATEGORY='gd'))
w('install/Games/PCSA00022/sce_sys/param.sfo', sfo(TITLE='Copia NoNpDrm', TITLE_ID='PCSA00022', CATEGORY='gd'))
w('install/Games/PCSA00022/eboot.bin', b'1')
w('install/cartucho.vci', b'1234')
w('install/roto.vpk', b'PK\x03\x04' + b'\0' * 50)
os.remove(os.path.join(root, 'install/roto.vpk'))
def app(tid, title, whole=True):
    w('vita/ux0/app/%s/sce_sys/param.sfo' % tid, sfo(TITLE=title, TITLE_ID=tid, CATEGORY='gd')); w('vita/ux0/app/%s/sce_sys/icon0.png' % tid, png)
    if whole: w('vita/ux0/app/%s/eboot.bin' % tid, b'1')
app('PCSB00033', 'Clásico'); app('YAAA00001', 'Ya Instalado'); app('PCSB00044', 'A medias', False)
vpk('install/ya.vpk', sfo(TITLE='Ya Instalado', TITLE_ID='YAAA00001', CATEGORY='gd'))
w('forwarders/0512345678901000.cfg', b'sdmc:/switch/vista/vista.nro\0sdmc:/switch/vista/vista.nro -r PCSB00033\0')
w('forwarders/055043a4e7895000.cfg', b'sdmc:/switch/vista/vista.nro\0sdmc:/switch/vista/vista.nro -r PCSB00044\0')
EOF
g++ -std=gnu++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -Iprojects/menu/src tools/vita_test/main.cpp projects/menu/src/core/VitaGames.cpp -o "$OUT/vita" -lz
"$OUT/vita" "$OUT/vista"
