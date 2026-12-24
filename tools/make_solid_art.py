#!/usr/bin/env python3
"""The faces of the game card and the box of CardsSolid.cpp. Our own drawings,
with no logos and nobody's artwork: the game's own picture goes on them.

    pip install pycairo && python3 tools/make_solid_art.py romfs/icons/cards/solid
"""
import math
import os
import sys

import cairo

W, H = 240, 354


def rrect(c, x, y, w, h, r):
    c.new_sub_path()
    for cx, cy, a in ((x + w - r, y + r, -.5), (x + w - r, y + h - r, 0), (x + r, y + h - r, .5), (x + r, y + r, 1)):
        c.arc(cx, cy, r, a * math.pi, (a + .5) * math.pi)
    c.close_path()


def grey(c, v, a=1.0):
    c.set_source_rgba(v, v, v * 1.05, a)


def outline(c):
    rrect(c, 2, 2, W - 4, H - 4, 20)     # clear pixels around: its edge is soft when it turns


def edge(c):
    outline(c)
    c.set_source_rgb(1, 1, 1)
    c.fill()


def shell(c, top, low):
    outline(c)
    g = cairo.LinearGradient(0, 0, 0, H)
    g.add_color_stop_rgb(0, top, top, top * 1.05)
    g.add_color_stop_rgb(1, low, low, low * 1.05)
    c.set_source(g)
    c.fill_preserve()
    c.clip_preserve()
    grey(c, 0.62, 0.55)
    c.set_line_width(5)
    c.stroke()
    c.reset_clip()


def front(c):
    shell(c, 0.32, 0.23)
    # The label sits in a place of its own.
    rrect(c, W * .1 - 5, H * .085 - 5, W * .8 + 10, H * .69 + 10, 8)
    grey(c, 0.12)
    c.fill()
    c.rectangle(W * .1, H * .085, W * .8, H * .69)
    grey(c, 0.88)
    c.fill()
    # Which way it goes in.
    c.move_to(W / 2 - 15, 300)
    c.line_to(W / 2 + 15, 300)
    c.line_to(W / 2, 320)
    c.close_path()
    grey(c, 0.13)
    c.fill()
    for x in (30, W - 42):
        rrect(c, x, 296, 12, 30, 5)
        grey(c, 0.16)
        c.fill()


def back(c):
    shell(c, 0.27, 0.20)
    rrect(c, 26, 28, W - 52, 178, 10)
    grey(c, 0.17)
    c.fill()
    rrect(c, 20, 226, W - 40, 104, 8)
    grey(c, 0.10)
    c.fill()
    for i in range(8):
        x = 29 + i * 23.2
        rrect(c, x, 234, 17, 88, 4)
        g = cairo.LinearGradient(x, 234, x + 17, 322)
        g.add_color_stop_rgb(0, 0.95, 0.79, 0.44)
        g.add_color_stop_rgb(.5, 0.82, 0.63, 0.30)
        g.add_color_stop_rgb(1, 0.93, 0.76, 0.42)
        c.set_source(g)
        c.fill()


def case(c):
    rrect(c, 1.5, 1.5, 197, 277, 8)
    c.set_source_rgb(1, 1, 1)
    c.fill()


def save(path, w, h, draw):
    s = cairo.ImageSurface(cairo.FORMAT_ARGB32, w, h)
    draw(cairo.Context(s))
    s.write_to_png(path)


out = sys.argv[1]
os.makedirs(out, exist_ok=True)
for name, draw in (("card_front", front), ("card_back", back), ("card_edge", edge)):
    save(os.path.join(out, name + ".png"), W, H, draw)
save(os.path.join(out, "case.png"), 200, 280, case)
