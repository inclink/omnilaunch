#!/usr/bin/env python3
# The graphics packs of cucholix's NX-IPS-romfs-compilation (MIT; its notice is in
# THIRD_PARTY_NOTICES.md) for HOME's Graphics tweaks: romfs/data/patches.tsv.
# Of each game: its id, its build, its version, what the pack does, and the bytes
# it changes. They come from the author's finished .ips; from his text only where
# there is none. Nothing of the game is in them, and the files that some packs
# bring besides (romfs) are left out: those belong to the game.
# Needs bsdtar (apt-get install libarchive-tools).
#   git clone --depth 1 https://github.com/ChanseyIsTheBest/NX-IPS-romfs-compilation /tmp/packs
#   curl -o /tmp/versions.json https://raw.githubusercontent.com/HamletDuFromage/switch-cheats-db/master/versions.json
#   python3 tools/make_patch_index.py /tmp/packs /tmp/versions.json romfs/data/patches.tsv
import json, os, re, subprocess, sys
root, versions, out = sys.argv[1:4]
owner = {}
for title, v in json.load(open(versions)).items():
    for number, build in v.items():
        if isinstance(build, str) and re.fullmatch('[0-9A-Fa-f]{16}', build):
            owner.setdefault(build.upper(), {}).setdefault(title.upper(), []).append(number)

def writes(text):
    """What a .pchtxt changes, as {place: byte}. None: something in it is not understood."""
    shift, on, got = 0, False, {}
    for line in text.splitlines():
        line = line.split('//')[0].strip()
        if not line or line[0] == '#': continue
        if line[0] == '@':
            w = line[1:].split()
            if not w: continue
            if w[0] == 'stop': break
            if w[0] in ('enabled', 'disabled'): on = w[0] == 'enabled'
            if w[0] == 'flag' and len(w) > 2 and w[1] == 'offset_shift': shift = int(w[2], 0)
            continue
        m = re.fullmatch(r'([0-9A-Fa-f]{8})\s+((?:[0-9A-Fa-f]{2})+)', line)
        if not m: return None
        if on: got.update({int(m[1], 16) + shift + i: x for i, x in enumerate(bytes.fromhex(m[2]))})
    return got or None

def ips(b):
    """What an .ips changes, the same way."""
    wide = b[:5] == b'IPS32'
    if not wide and b[:5] != b'PATCH': return None
    w, end, p, got = (4, b'EEOF', 5, {}) if wide else (3, b'EOF', 5, {})
    while b[p:p + w] != end:
        if p + w + 2 > len(b): return None
        at, n, p = int.from_bytes(b[p:p + w], 'big'), int.from_bytes(b[p + w:p + w + 2], 'big'), p + w + 2
        if n == 0: v, p = b[p + 2:p + 3] * int.from_bytes(b[p:p + 2], 'big'), p + 3
        else: v, p = b[p:p + n], p + n
        got.update({at + i: x for i, x in enumerate(v)})
    return got or None

def pack(got):
    runs = []
    for at in sorted(got):
        if runs and runs[-1][0] + len(runs[-1][1]) == at: runs[-1][1].append(got[at])
        else: runs.append((at, bytearray([got[at]])))
    return ' '.join('%X:%s' % (at, v.hex().upper()) for at, v in runs)

def finished(folder, files):
    """The .ips in the archives of a folder: {build: bytes}."""
    out = {}
    for f in sorted(files):
        if f.lower().endswith('.ips'): out[f[:-4].upper()] = open(os.path.join(folder, f), 'rb').read()
        if not f.lower().endswith(('.rar', '.zip', '.7z')): continue
        at = os.path.join(folder, f)
        for name in subprocess.run(['bsdtar', 'tf', at], capture_output=True, text=True).stdout.splitlines():
            base = os.path.basename(name)
            if re.fullmatch(r'[0-9A-Fa-f]{32,64}\.ips', base): out[base[:-4].upper()] = subprocess.run(['bsdtar', 'xOf', at, name], capture_output=True).stdout
    return out

rows, left, twice = {}, [], set()
for folder, dirs, files in sorted(os.walk(root)):
    dirs[:] = [d for d in dirs if d != '.git']
    notes = ''.join(open(os.path.join(folder, f), errors='replace').read() + '\n' for f in sorted(files) if f.startswith('description'))
    done, texts = finished(folder, files), {}
    for f in sorted(files):
        if not f.endswith('.pchtxt'): continue
        text = open(os.path.join(folder, f), errors='replace').read()
        build = re.search(r'@nsobid[- ]([0-9A-Fa-f]{32,64})\b', text)
        if build: texts[build[1].upper()] = text
        else: left.append((os.path.relpath(folder, root), f, 'without its build'))
    for build in sorted(set(done) | set(texts)):
        where = os.path.relpath(folder, root)
        text = texts.get(build, '')
        got = ips(done[build]) if build in done else writes(text)
        if not got or len(build) % 2: left.append((where, build[:16], 'not understood')); continue
        if min(got) < 0x100: left.append((where, build[:16], 'writes on the header')); continue
        titles = owner.get(build[:16], {})
        said = re.search(r'\[([0-9A-Fa-f]{16})\]', text)
        # The text names the update, whose id is the game's with 0x800 more.
        base = '%016X' % (int(said[1], 16) & ~0x800) if said else None
        title = base if base in titles or not titles else sorted(titles)[0]
        if not title: left.append((where, build[:16], 'no game')); continue
        number = min((int(n) for n in titles.get(title, []) if n.isdigit()), default=-1)
        code = [l.lower() for l in text.splitlines() if re.match('[0-9A-Fa-f]{8} ', l)]
        kind = (notes.lower().splitlines() or [''])[0]
        only_code = 'romfs' not in kind
        tags = []
        for tag, place in (('hand', 'handheld'), ('dock', 'docked')):
            found = 0
            for l in notes.lower().splitlines():
                l = l.strip()
                if not l.startswith('-') or not re.search('resolution', l) or re.search('shadow|reflect|interface|transparen|min |minimum|dynamic|svoti|texture|optional', l): continue
                sizes = [(m.start(), min(int(m[1]), int(m[2] or m[1]))) for m in re.finditer(r'(\d{3,4})(?:x(\d{3,4}))?p?\b', l)]
                if ' to ' in l and ' from ' in l and l.index(' from ') < l.index(' to '): sizes = [x for x in sizes if x[0] > l.index(' to ')]
                marks = [m.start() for m in re.finditer(r'\(?[a-z|]*' + place, l)]
                if not marks or not sizes: continue
                before = [h for at, h in sizes if at < marks[0]]
                # "720p (Handheld) / 1080p (Docked)": the nearest one before it.
                if before: found = max(found, before[-1])
            # Said of the whole mod, part of which may be in files that are not here: it counts when the code writes it.
            wrote = found and any('#%#x' % found in l or '#%d' % found in l or '%dp' % found in l or re.search(place + r'.*(res|scal)|(res[xy]?|scal\w*) .*' + place, l) for l in code)
            if 480 <= found <= 1440 and (only_code or wrote): tags.append(f'{tag}{found}')
        low = '\n'.join(code) + ('\n' + '\n'.join(l for l in notes.lower().splitlines() if l.startswith('-')) if only_code else '')
        if re.search(r'60 ?fps|to 60|framerate set to 60', low): tags.append('fps60')
        if re.search(r'30 ?fps', low) and 'pause menu' not in low: tags.append('fps30')
        if re.search(r'(disabled?|no) (dynamic res|downscal|resolution scal|scaling|internal screenp)', low): tags.append('fixed')
        if re.search(r'aniso', low): tags.append('aniso')
        if re.search(r'lod bias|mipbias', low): tags.append('sharp')
        if re.search(r'(improve[sd]*|increased) lod|draw distance|lod switch|lod distance|rendering distance', low): tags.append('far')
        if re.search(r'shadow', low): tags.append('shadow')
        if build[:16] in rows:
            if rows[build[:16]][4] != pack(got): twice.add(build[:16]); left.append((where, build[:16], 'two different ones for that build'))
            continue
        rows[build[:16]] = (title, build, str(number), ','.join(tags), pack(got))
for b in twice: rows.pop(b)
with open(out, 'w') as f:
    f.write('# NX-IPS-romfs-compilation, (c) 2025 cucholix, MIT License\n')
    for r in sorted(rows.values()): f.write('\t'.join(r) + '\n')
print(len(rows), 'packs of', len({r[0] for r in rows.values()}), 'games; left out:', *left, sep='\n  ')
