#!/usr/bin/env python3
"""Build romfs/data/arcade_art.tsv: arcade set name -> libretro picture names.

Arcade ROMs are called "sf2.zip", while the libretro thumbnail library names
its pictures after the full title ("Street Fighter II_ The World Warrior
(World 910522).png"). This table joins both, only with pictures that exist.

Usage (offline; the inputs are downloaded separately):

    python tools/make_arcade_index.py LISTS fbneo.dat mame2003-plus.xml romfs/data/arcade_art.tsv

LISTS is a folder with one text file per library folder and kind, as printed
by `git ls-tree -z --name-only HEAD Named_Boxarts/` (one name per line):
MAME.Named_Boxarts, FBNeo_-_Arcade_Games.Named_Titles...

Output: "<set>\t<box>\t<title>\t<snap>\t<logo>\n" sorted by set. A picture is
"M<name>" (MAME) or "F<name>" (FBNeo - Arcade Games); empty: none; "=": the
same as the column before it.
"""
import os
import re
import sys
import xml.etree.ElementTree as ET

KINDS = ["Named_Boxarts", "Named_Titles", "Named_Snaps", "Named_Logos"]
REPOS = [("M", "MAME"), ("F", "FBNeo_-_Arcade_Games")]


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


def main():
    lists, fbneo, mame, out = sys.argv[1:5]
    have = {}
    for kind in KINDS:
        have[kind] = []
        for letter, repo in REPOS:
            with open(os.path.join(lists, f"{repo}.{kind}"), encoding="utf-8") as f:
                names = {os.path.basename(x.rstrip("\n"))[:-4] for x in f if x.rstrip("\n").endswith(".png")}
            by_base = {}
            for n in sorted(names, key=lambda n: (len(n), n)):
                by_base.setdefault(base_key(n), n)
            by_base.pop("", None)
            have[kind].append((letter, names, by_base))
    titles, parent = {}, {}
    for path in (fbneo, mame):
        for el in games(path):
            name, desc = el.get("name"), el.findtext("description")
            if name and desc:
                titles.setdefault(name.lower(), [])
                if desc not in titles[name.lower()]:
                    titles[name.lower()].append(desc)
                if el.get("cloneof"):
                    parent.setdefault(name.lower(), el.get("cloneof").lower())
    rows, hits = [], [0] * len(KINDS)
    for name in sorted(titles):
        own = [file_name(t) for t in titles[name]]
        family = [file_name(t) for t in titles.get(parent.get(name, ""), [])]
        cols = []
        for kind in KINDS:
            pick = ""
            for exact in (True, False):
                for group in (own, family):
                    for cand in group:
                        for letter, names, by_base in have[kind]:
                            if pick:
                                break
                            if exact and cand in names:
                                pick = letter + cand
                            elif not exact and base_key(cand) in by_base:
                                pick = letter + by_base[base_key(cand)]
            cols.append(pick)
        if not any(cols):
            continue
        for i, c in enumerate(cols):
            hits[i] += bool(c)
        short = [c if i == 0 or not c or c != cols[i - 1] else "=" for i, c in enumerate(cols)]
        rows.append("\t".join([name] + short))
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(rows) + "\n")
    print(f"{len(rows)} of {len(titles)} sets; " + ", ".join(f"{k} {h}" for k, h in zip(KINDS, hits)))


if __name__ == "__main__":
    main()
