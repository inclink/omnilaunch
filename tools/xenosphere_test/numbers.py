#!/usr/bin/env python3
"""The numbers of kBuilds in core/Xenosphere.cpp: downloads Atmosphere's own release
and the standard Xenosphere of each version, checks that the second is the first with
another kernel and Loader and nothing else, and says the SHA-256 of both package3.
    python3 tools/xenosphere_test/numbers.py <folder> <version of Atmosphere>...
Leaves off-<version>, xeno-<version> and xenosphere-<version>.zip in the folder."""
import hashlib, io, os, re, struct, sys, urllib.error, urllib.parse, urllib.request, zipfile
get = lambda u: urllib.request.urlopen(u).read()
sha = lambda b: hashlib.sha256(b).hexdigest()
def parts(b):
    t, c = struct.unpack_from('<II', b, 0x2c)
    out = {}
    for i in range(c):
        o, n = struct.unpack_from('<II', b, t + i * 32)
        out[b[t + i * 32 + 16:t + i * 32 + 32].split(b'\0')[0].decode()] = b[o:o + n]
    return out
folder = sys.argv[1]; os.makedirs(folder, exist_ok=True)
for v in sys.argv[2:]:
    for tag in (v, v + '-prerelease'):
        try: z = get('https://github.com/aks796/xenosphere/releases/download/%s/xenosphere-%s.zip' % (tag, v)); break
        except urllib.error.HTTPError: z = None
    if not z: print(v, 'no Xenosphere'); continue
    f = zipfile.ZipFile(io.BytesIO(z)); x = f.read('atmosphere/package3')
    name = re.search(r'from (atmosphere-\S+\.zip)', f.read('atmosphere/xenosphere.txt').decode()).group(1)
    o = None
    for t in (tag, v):
        try: o = zipfile.ZipFile(io.BytesIO(get('https://github.com/Atmosphere-NX/Atmosphere/releases/download/%s/%s' % (t, urllib.parse.quote(name))))).read('atmosphere/package3'); break
        except urllib.error.HTTPError: pass
    if not o: print(v, 'no official', name); continue
    a, b = parts(o), parts(x)
    changed = sorted(n for n in set(a) | set(b) if a.get(n) != b.get(n))
    for n, d in (('off-' + v, o), ('xeno-' + v, x), ('xenosphere-%s.zip' % v, z)): open(os.path.join(folder, n), 'wb').write(d)
    print('    {{%s}, "%s", "%s",\n     "%s"},%s' % (v.replace('.', ', '), tag, sha(o), sha(x), '' if changed == ['Loader', 'mesosphere'] else '  // !! ' + str(changed)))
