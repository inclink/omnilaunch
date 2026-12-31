#!/usr/bin/env python3
"""Build romfs/data/thumbs/*.tsv and romfs/data/arcade_art.tsv: what the
libretro thumbnail library (https://github.com/libretro-thumbnails) holds.

With the real names at hand the menu asks only for pictures that exist,
instead of guessing names against the network.

Usage (offline; the inputs are downloaded separately):

    python tools/make_rom_art_index.py LISTS fbneo.dat mame2003-plus.xml romfs/data

LISTS is a folder with one text file per repository and kind, named like
"MAME.Named_Boxarts" and filled by (one name per line)
`git ls-tree -z --name-only HEAD Named_Boxarts/ | tr '\\0' '\\n'`.

Some pictures are links to another one, which GitHub serves as a line of text:
"<repository>.links" lists them, "Named_Logos/<name>.png\\t<target>.png".

thumbs/<repository>.tsv: "<kinds>\\t<name>[\\t<picture>]\\n"; kinds is a hex
digit, 1 box + 2 title screen + 4 snapshot + 8 logo. A third column is the
picture a name is linked to, kept when the game is called something else there.

arcade_art.tsv: "<set>\\t<title>\\t<box>\\t<title screen>\\t<snap>\\t<logo>\\n",
sorted by set: arcade ROMs have short names ("mslug4.zip"). A picture is
"M<name>" (MAME) or "F<name>" (FBNeo - Arcade Games); empty: none; "=": the
same as the column before it.
"""
import os
import re
import sys
import xml.etree.ElementTree as ET

KINDS = ["Named_Boxarts", "Named_Titles", "Named_Snaps", "Named_Logos"]
ARCADE = [("M", "MAME"), ("F", "FBNeo_-_Arcade_Games")]
REPOS = ["Nintendo_-_Super_Nintendo_Entertainment_System", "Nintendo_-_Game_Boy_Advance", "Nintendo_-_Nintendo_64",
         "Sony_-_PlayStation", "Sony_-_PlayStation_Portable", "Sega_-_Mega_Drive_-_Genesis",
         "Sega_-_Master_System_-_Mark_III", "Sega_-_Game_Gear", "Nintendo_-_Nintendo_DS",
         "Nintendo_-_Nintendo_Entertainment_System", "Nintendo_-_Game_Boy", "Nintendo_-_Game_Boy_Color",
         "Nintendo_-_GameCube", "Nintendo_-_Wii", "Nintendo_-_Wii_U", "Nintendo_-_Nintendo_3DS"]
ODD = re.compile(r"[(\[](beta|proto|demo|sample|kiosk|hack|pirate|b\]|aftermarket|virtual console|test program|unl\)|(h|p|t)\d*[ \]]|(b|o)\d*\]|tr [a-z])", re.I)


def names_of(lists, repo, kind):
    with open(os.path.join(lists, f"{repo}.{kind}"), encoding="utf-8") as f:
        return {os.path.basename(x.rstrip("\n"))[:-4] for x in f if x.rstrip("\n").endswith(".png")}


def links_of(lists, repo, kind):
    """Linked name -> the real picture's name."""
    with open(os.path.join(lists, f"{repo}.links"), encoding="utf-8") as f:
        rows = [x.rstrip("\n").split("\t") for x in f if x.startswith(kind + "/")]
    raw = {a[len(kind) + 1:-4]: b[:-4] for a, b in rows}
    real = names_of(lists, repo, kind) - raw.keys()
    out = {}
    for name, target in raw.items():
        for _ in range(8):
            if target not in raw:
                break
            target = raw[target]
        out[name] = target if target in real else None
    return out


def file_name(title):
    return re.sub(r'[&*/:`<>?\\|"]', "_", title)


def base_key(name):
    return re.sub(r"[^a-z0-9]", "", re.split(r"[(\[]", name)[0].lower())


def games(path):
    """Every <game> of a dat. MAME 2003-Plus's file lacks its closing tag."""
    try:
        for _, el in ET.iterparse(path):
            if el.tag == "game":
                yield el
                el.clear()
    except ET.ParseError as e:
        if "no element found" not in str(e):
            raise


def consoles(lists, out):
    os.makedirs(os.path.join(out, "thumbs"), exist_ok=True)
    for repo in REPOS:
        kinds, alias = {}, {}
        for bit, kind in enumerate(KINDS):
            links = links_of(lists, repo, kind)
            for n in names_of(lists, repo, kind):
                if n not in links:
                    kinds[n] = kinds.get(n, 0) | 1 << bit
                elif (links[n] and base_key(links[n]) != base_key(n) and
                      re.findall(r"\d+", base_key(links[n])) == re.findall(r"\d+", base_key(n))):  # never a sequel's
                    alias[(n, links[n])] = alias.get((n, links[n]), 0) | 1 << bit
        # A demo or a hack is only worth its line when the game has no other.
        normal = {}
        for n, k in kinds.items():
            if not ODD.search(n):
                normal[base_key(n)] = normal.get(base_key(n), 0) | k
        rows = [f"{k:x}\t{n}" for n, k in sorted(kinds.items()) if not (ODD.search(n) and k & ~normal.get(base_key(n), 0) == 0)]
        rows += [f"{k:x}\t{n}\t{t}" for (n, t), k in sorted(alias.items()) if not ODD.search(n)]
        with open(os.path.join(out, "thumbs", repo + ".tsv"), "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(rows) + "\n")
        print(f"{repo}: {len(rows)} of {len(kinds)} names")


def arcade(lists, dats, out):
    have = {}
    for kind in KINDS:
        have[kind] = []
        for letter, repo in ARCADE:
            links = links_of(lists, repo, kind)
            names = {n: links.get(n, n) for n in names_of(lists, repo, kind) if links.get(n, n)}
            by_base = {}
            for n in sorted(names, key=lambda n: (len(n), n)):
                by_base.setdefault(base_key(n), n)
            by_base.pop("", None)
            have[kind].append((letter, names, by_base))
    titles, parent = {}, {}
    for path in dats:
        for el in games(path):
            name, desc = el.get("name"), el.findtext("description")
            if name and desc:
                name = name.lower()
                titles.setdefault(name, [])
                if desc not in titles[name]:
                    titles[name].append(desc)
                if el.get("cloneof"):
                    parent.setdefault(name, el.get("cloneof").lower())
    rows, hits = [], [0] * len(KINDS)
    for name in sorted(titles):
        own = [file_name(t) for t in titles[name]]
        family = [file_name(t) for t in titles.get(parent.get(name, ""), [])]
        cols = []
        for kind in KINDS:
            pick = ""
            for exact in (True, False):
                for cand in own + family:
                    for letter, names, by_base in have[kind]:
                        if pick:
                            break
                        if exact and cand in names:
                            pick = letter + names[cand]
                        elif not exact and base_key(cand) in by_base:
                            pick = letter + names[by_base[base_key(cand)]]
            cols.append(pick)
        for i, c in enumerate(cols):
            hits[i] += bool(c)
        short = [c if i == 0 or not c or c != cols[i - 1] else "=" for i, c in enumerate(cols)]
        # "The King of Fighters '98 - X / King of Fighters '98 - Y (NGM-2420)"
        title = re.split(r"\s[(\[]", titles[name][0])[0].split(" / ")[0].replace("\t", " ").strip()
        rows.append("\t".join([name, title] + short))
    with open(os.path.join(out, "arcade_art.tsv"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(rows) + "\n")
    print(f"arcade: {len(rows)} sets; " + ", ".join(f"{k} {h}" for k, h in zip(KINDS, hits)))


if __name__ == "__main__":
    consoles(sys.argv[1], sys.argv[4])
    arcade(sys.argv[1], sys.argv[2:4], sys.argv[4])
