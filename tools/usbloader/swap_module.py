#!/usr/bin/env python3
"""Puts a new ams_mitm in a package3 made before by make_package.py, as a
separate Hekate entry: the package3 the console starts with is not touched.

    swap_module.py --from PREVIOUS.zip (or its atmosphere/package3) --mitm ams_mitm-1.4.0-prisma2.kip --out FOLDER
"""
import argparse
import hashlib
import os
import zipfile

from make_package import build, more_system_memory, parse

ENTRY = '[PRISMA USB NUEVO (PRUEBA)]\r\npkg3=atmosphere/package3-prueba\r\nemummc_force_disable=1\r\n'


def swap(base, mitm, loader=None):
    before = parse(base)[1]
    kernel = before['mesosphere']['blob']
    assert build(base, kernel, {}) == base, 'cannot rebuild the previous package3'
    new = {'ams_mitm': mitm}
    if loader:
        # From Xenosphere's own package3, what make_package.py does.
        kernel = more_system_memory(kernel)
        new['Loader'] = loader
    result = build(base, kernel, new)
    after = parse(result)[1]
    assert list(after) == list(before)
    for name, part in after.items():
        want = kernel if name == 'mesosphere' else new.get(name, before[name]['blob'])
        assert part['blob'] == want, name
    return result


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--from', dest='base', required=True)
    ap.add_argument('--mitm', required=True)
    ap.add_argument('--loader', help="loader-uln-xeno.kip, when --from is Xenosphere's package3 and not one of ours")
    ap.add_argument('--out', required=True)
    args = ap.parse_args()
    if zipfile.is_zipfile(args.base):
        with zipfile.ZipFile(args.base) as z:
            base = z.read('atmosphere/package3')
    else:
        base = open(args.base, 'rb').read()
    result = swap(base, open(args.mitm, 'rb').read(), open(args.loader, 'rb').read() if args.loader else None)
    files = {'atmosphere/package3-prueba': result, 'bootloader/ini/prisma-nuevo.ini': ENTRY.encode()}
    print(hashlib.sha256(base).hexdigest(), 'previous package3')
    for name, blob in files.items():
        path = os.path.join(args.out, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(blob)
        print(hashlib.sha256(blob).hexdigest(), name)


if __name__ == '__main__':
    main()
