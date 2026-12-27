#!/usr/bin/env python3
"""The page of the second screen as a C++ header inside melonDS: the real source
is index.html, here.   python3 pack.py <PrismaPage.h>"""
import base64, os, sys
here = os.path.dirname(os.path.abspath(__file__))
html = open(os.path.join(here, 'index.html'), encoding='utf-8').read()
html = html.replace('@CLIP@', base64.b64encode(open(os.path.join(here, 'awake.mp4'), 'rb').read()).decode())
assert ')PRISMA"' not in html
parts = [html[i:i + 8000] for i in range(0, len(html), 8000)]
with open(sys.argv[1], 'w', encoding='utf-8') as f:
    f.write('#pragma once\n// Made by projects/ds/page/pack.py of Prisma HOME from index.html: change it there.\n'
            'namespace Prisma::Tv { static const char kPage[] =\n' + '\n'.join('R"PRISMA(' + p + ')PRISMA"' for p in parts) + ';\n}\n')
