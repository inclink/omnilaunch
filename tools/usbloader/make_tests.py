#!/usr/bin/env python3
"""A test package3 that boots from its own Hekate entry.

    make_tests.py --ams A.zip --xeno X.zip --loader loader-uln-xeno.kip --mitm ams_mitm-arreglo1.kip --out FOLDER

The card's own atmosphere/package3 is not touched: a test that hangs is left by
turning the console off and starting the usual entry. Hekate takes the kernel
from the package3 itself, not from atmosphere/mesosphere.bin.
"""
import argparse
import hashlib
import os
import zipfile

from make_package import CONFIG, build, more_system_memory, parse

INI = '''[PRISMA CON USB (PRUEBA)]
pkg3=atmosphere/package3-usb
emummc_force_disable=1
'''


def main():
    ap = argparse.ArgumentParser()
    for name in ('ams', 'xeno', 'loader', 'mitm', 'out'):
        ap.add_argument('--' + name, required=True)
    a = ap.parse_args()
    base = zipfile.ZipFile(a.ams).read('atmosphere/package3')
    xeno = zipfile.ZipFile(a.xeno).read('atmosphere/package3')
    current = parse(xeno)[1]
    kernel = more_system_memory(current['mesosphere']['blob'])
    test = build(base, kernel, {'Loader': open(a.loader, 'rb').read(), 'ams_mitm': open(a.mitm, 'rb').read()})
    got = {n for n, p in parse(test)[1].items() if p['blob'] != current[n]['blob']}
    assert got == {'mesosphere', 'Loader', 'ams_mitm'}, got
    for name, data in {'atmosphere/package3-usb': test,
                       'bootloader/ini/prisma-pruebas.ini': INI.replace('\n', '\r\n').encode(),
                       'usbloadernx/config.ini': CONFIG.encode()}.items():
        path = os.path.join(a.out, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, 'wb').write(data)
        print(hashlib.sha256(data).hexdigest(), name)


if __name__ == '__main__':
    main()
