#!/usr/bin/env python3
"""Puts together Atmosphère 1.12.2 with USB Loader NX and Xenosphere.

    make_package.py --ams ATMOSPHERE.zip --xeno XENOSPHERE.zip --uln USB-LOADER-NX.zip
                    --loader loader-uln-xeno.kip --mitm ams_mitm-1.4.0-prisma2.kip --out FOLDER

The base is the official package3. Only three of its parts change:
  mesosphere  Xenosphere's kernel from its zip, with one instruction changed (see POOL)
  ams_mitm    USB Loader NX's module, built by .github/workflows/usbloader-mitm.yml
              with sm-sesion-propia.patch and prisma-modulo.patch (the release hangs at boot on this console)
  Loader      built by .github/workflows/usbloader-loader.yml (both projects)
stratosphere.romfs and every Hekate file stay as they are on the card.
"""
import argparse
import hashlib
import os
import struct
import zipfile

HEADER = struct.Struct('<IIBBBBI16s')
META = struct.Struct('<8sII32s')
KIP, EMUMMC = 6, 8
AREA, AREA_END, METAS = 0x100000, 0x400000, 0x400

# What the kernel moves from the Applet pool to the System pool on firmware
# 21.0-22.x. Official: 7 MB, of which this console has 7 free, and USB Loader
# NX's module takes 6.2 more. The daemon of build 91 gave 6 MB back to Applet,
# so 13 leaves both pools with the free memory they had before.
# In the source: ExtraSystemMemoryForAtmosphere_21_0_0 = 7_MB -> 13_MB
# (KSystemControl::Init::GetAppletPoolSize).
POOL_OLD = struct.pack('<I', 0xD15C0260)  # sub x0, x19, #0x700, lsl #12
POOL_NEW = struct.pack('<I', 0xD1740260)  # sub x0, x19, #0xd00, lsl #12


def more_system_memory(kernel):
    assert kernel.count(POOL_OLD) == 1 and kernel.index(POOL_OLD) == 0x3F594, 'not the expected kernel'
    return kernel.replace(POOL_OLD, POOL_NEW)


# Off at first: with it on, every SD access of Vista and RetroArch goes through
# ams.mitm, which is where the memory is short.
CONFIG = '[format]\nversion = 1\n\n[usbloadernx]\nhomebrew_access = 0\nhide_when_removed = 1\n'

# The way back: the card's package3 before USB Loader NX, as its own entry.
INI = '[PRISMA SIN USB (RESPALDO)]\r\npkg3=atmosphere/package3-sinusb\r\nemummc_force_disable=1\r\n'


def parse(data):
    assert data[:4] == b'PK31', 'not a package3'
    table, count = struct.unpack_from('<II', data, 0x2C)
    parts = []
    for i in range(count):
        off, size, kind, a, b, c, d, name = HEADER.unpack_from(data, table + 32 * i)
        parts.append(dict(i=i, off=off, size=size, kind=kind, extra=(a, b, c, d),
                          name=name.rstrip(b'\0').decode(), blob=bytes(data[off:off + size])))
    return table, {p['name']: p for p in parts}


def build(base, kernel, kips):
    data = bytearray(base)
    table, parts = parse(data)
    meso = parts['mesosphere']
    assert len(kernel) == meso['size'], 'kernel of another size'
    data[meso['off']:meso['off'] + len(kernel)] = kernel
    ordered = [p for p in parts.values() if p['kind'] == EMUMMC]
    ordered += sorted((p for p in parts.values() if p['kind'] == KIP), key=lambda p: p['off'])
    assert ordered[0]['off'] == AREA
    for name, blob in kips.items():
        assert parts[name]['kind'] == KIP and blob[0x10:0x18] == parts[name]['blob'][0x10:0x18], name
        parts[name]['blob'] = blob
    data[AREA:AREA_END] = b'\xCC' * (AREA_END - AREA)
    at = AREA
    for i, p in enumerate(ordered):
        blob = p['blob']
        assert at + len(blob) <= AREA_END, 'the KIPs do not fit'
        data[at:at + len(blob)] = blob
        program = bytes(data[METAS + META.size * i:][:8])
        assert program == blob[0x10:0x18], p['name']
        META.pack_into(data, METAS + META.size * i, program, at - AREA, len(blob), hashlib.sha256(blob).digest())
        HEADER.pack_into(data, table + 32 * p['i'], at, len(blob), p['kind'], *p['extra'], p['name'].encode())
        at = (at + len(blob) + 15) & ~15
    return bytes(data)


def main():
    ap = argparse.ArgumentParser()
    for name in ('ams', 'xeno', 'uln', 'loader', 'mitm', 'out'):
        ap.add_argument('--' + name, required=True)
    args = ap.parse_args()
    read = lambda path, name: zipfile.ZipFile(path).read(name)
    base = read(args.ams, 'atmosphere/package3')
    kernel = read(args.xeno, 'atmosphere/mesosphere.bin')
    assert parse(read(args.xeno, 'atmosphere/package3'))[1]['mesosphere']['blob'] == kernel

    # The method is right if it gives back the official file and Xenosphere's own.
    official = parse(base)[1]
    xeno = read(args.xeno, 'atmosphere/package3')
    assert build(base, official['mesosphere']['blob'], {}) == base, 'cannot rebuild the official package3'
    assert build(base, kernel, {'Loader': parse(xeno)[1]['Loader']['blob']}) == xeno, "cannot rebuild Xenosphere's package3"

    new = {'Loader': open(args.loader, 'rb').read(), 'ams_mitm': open(args.mitm, 'rb').read()}
    kernel = more_system_memory(kernel)
    result = build(base, kernel, new)
    for name, part in parse(result)[1].items():
        same = part['blob'] == official[name]['blob']
        assert same == (name not in ('mesosphere', 'Loader', 'ams_mitm')), name
        print('%-16s %s %s' % (name, hashlib.sha256(part['blob']).hexdigest()[:16], '' if same else '<- changed'))

    files = {
        'atmosphere/package3': result,
        'atmosphere/package3-sinusb': xeno,
        'atmosphere/mesosphere.bin': kernel,
        'bootloader/ini/prisma-pruebas.ini': INI.encode(),
        'usbloadernx/config.ini': CONFIG.encode(),
        'usbloadernx/templates/config.ini': read(args.uln, 'usb-loader-nx/SD/usbloadernx/templates/config.ini'),
        'switch/USBLoaderNX-Manager.nro': read(args.uln, 'usb-loader-nx/SD/switch/USBLoaderNX-Manager.nro'),
    }
    for name, blob in files.items():
        path = os.path.join(args.out, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(blob)
        print(hashlib.sha256(blob).hexdigest(), name)


if __name__ == '__main__':
    main()
