#!/usr/bin/env python3
"""Draws the controllers of the Controllers screen (CardsPads.cpp).

All the controllers are these drawings since Prisma HOME 2.2; the console
between the Joy-Con comes from tools/make_owner_art.py (`console` is not
written here unless asked for: a second argument "console").

Our own simplified drawings, no console pictures and no logos. Two layers per
controller: `<name>_body.png` is light grey with its shading, and the menu
multiplies it by the controller's real colour; `<name>_top.png` goes over it
as it is (rim, sticks, buttons).

    pip install pycairo && python3 tools/make_pad_art.py romfs/icons/cards/pads
"""
import math
import os
import sys

import cairo

W, H = 240, 176          # full controllers
JW, JH = 84, 176         # one Joy-Con
DARK = (0.10, 0.11, 0.14)


def rrect(c, x, y, w, h, r, r2=None):
    """r: left corners, r2: right corners."""
    r2 = r if r2 is None else r2
    c.new_sub_path()
    c.arc(x + w - r2, y + r2, r2, -math.pi / 2, 0)
    c.arc(x + w - r2, y + h - r2, r2, 0, math.pi / 2)
    c.arc(x + r, y + h - r, r, math.pi / 2, math.pi)
    c.arc(x + r, y + r, r, math.pi, 1.5 * math.pi)
    c.close_path()


def dot(c, x, y, r, fill, rim=0.30):
    c.new_path()
    c.arc(x, y, r, 0, 2 * math.pi)
    c.set_source_rgb(*fill)
    c.fill_preserve()
    c.set_source_rgba(1, 1, 1, rim)
    c.set_line_width(1.4)
    c.stroke()


def stick(c, x, y, r):
    dot(c, x, y, r, (0.07, 0.08, 0.10), 0.34)
    g = cairo.RadialGradient(x - r * .25, y - r * .3, r * .1, x, y, r * .74)
    g.add_color_stop_rgb(0, 0.40, 0.42, 0.47)
    g.add_color_stop_rgb(1, 0.17, 0.18, 0.21)
    c.new_path()
    c.arc(x, y, r * .72, 0, 2 * math.pi)
    c.set_source(g)
    c.fill()


def cross(c, x, y, s, fill=DARK):
    t = s * .36
    c.new_path()
    for px, py in ((-t, -s), (t, -s), (t, -t), (s, -t), (s, t), (t, t), (t, s), (-t, s), (-t, t), (-s, t), (-s, -t), (-t, -t)):
        c.line_to(x + px, y + py)
    c.close_path()
    c.set_line_join(cairo.LINE_JOIN_ROUND)
    c.set_source_rgb(*fill)
    c.fill_preserve()
    c.set_source_rgba(1, 1, 1, 0.30)
    c.set_line_width(1.4)
    c.stroke()


def four(c, x, y, gap, r, fills):
    for (dx, dy), f in zip(((0, -1), (1, 0), (0, 1), (-1, 0)), fills):
        dot(c, x + dx * gap, y + dy * gap, r, f)


def pill(c, x, y, w, h, fill=DARK, turn=0.0):
    c.save()
    c.translate(x, y)
    c.rotate(turn)
    rrect(c, -w / 2, -h / 2, w, h, min(w, h) / 2)
    c.set_source_rgb(*fill)
    c.fill_preserve()
    c.set_source_rgba(1, 1, 1, 0.28)
    c.set_line_width(1.2)
    c.stroke()
    c.restore()


# Outlines, each one closed and symmetric where it should be.
def mirrored(c, pts):
    """pts: start, then bezier triples of the right half; the left mirrors it."""
    x0, y0 = pts[0]
    c.move_to(x0, y0)
    cur, segs = (x0, y0), []
    for a, b, d in pts[1]:
        c.curve_to(*a, *b, *d)
        segs.append((cur, a, b, d))
        cur = d
    m = lambda p: (W - p[0], p[1])
    for s, a, b, _ in reversed(segs):
        c.curve_to(*m(b), *m(a), *m(s))
    c.close_path()


def pro_shape(c):
    mirrored(c, ((120, 22), (
        ((140, 22), (150, 14), (170, 16)),
        ((196, 18), (208, 34), (214, 62)),
        ((222, 98), (230, 130), (222, 150)),
        ((214, 168), (196, 162), (186, 148)),
        ((176, 133), (168, 124), (150, 124)),
        ((140, 124), (130, 124), (120, 124)))))


# Two more that can be paired, told apart by where their sticks are: both low
# with a touch surface, or one high and one low.
def ps4_shape(c):
    mirrored(c, ((120, 26), (
        ((138, 26), (150, 26), (160, 23)),
        ((178, 18), (196, 22), (203, 42)),
        ((213, 72), (224, 108), (225, 136)),
        ((226, 160), (204, 164), (194, 146)),
        ((186, 131), (180, 118), (164, 116)),
        ((148, 114), (134, 115), (120, 115)))))


def xbox_shape(c):
    mirrored(c, ((120, 24), (
        ((136, 24), (144, 18), (158, 16)),
        ((184, 13), (203, 28), (211, 58)),
        ((220, 92), (230, 124), (223, 146)),
        ((216, 166), (198, 162), (184, 144)),
        ((174, 131), (164, 122), (148, 122)),
        ((138, 122), (130, 122), (120, 122)))))


def genesis_shape(c):
    mirrored(c, ((120, 46), (
        ((146, 46), (160, 34), (182, 36)),
        ((214, 40), (232, 70), (228, 106)),
        ((225, 134), (202, 146), (184, 130)),
        ((168, 116), (150, 112), (120, 112)))))


def n64_shape(c):
    mirrored(c, ((120, 20), (
        ((144, 20), (156, 26), (176, 28)),
        ((204, 30), (218, 48), (220, 76)),
        ((222, 104), (222, 124), (214, 140)),
        ((206, 154), (192, 150), (188, 136)),
        ((184, 118), (182, 104), (166, 98)),
        ((150, 94), (142, 100), (140, 116)),
        ((138, 134), (136, 164), (120, 164)))))


def snes_shape(c):
    c.new_sub_path()
    c.arc(62, 88, 48, 0.62, 2 * math.pi - 0.62)
    c.line_to(178 - 48 * math.cos(.62), 88 - 48 * math.sin(.62))
    c.arc(178, 88, 48, math.pi + 0.62, math.pi - 0.62)
    c.close_path()


def nes_shape(c):
    rrect(c, 14, 46, 212, 88, 9)


def joy_shape(left):
    def f(c):
        rrect(c, 14, 6, 56, 164, 28 if left else 6, 6 if left else 28)
    return f


GREY = (0.24, 0.25, 0.29)


def pro_top(c):
    stick(c, 74, 56, 17)
    stick(c, 146, 88, 17)
    cross(c, 94, 88, 14)
    four(c, 168, 56, 14, 7.4, [GREY] * 4)
    for x in (107, 133):
        dot(c, x, 44, 3.6, GREY)
    for x in (110, 130):
        dot(c, x, 62, 3.6, GREY)


def ps4_top(c):
    rrect(c, 92, 34, 56, 31, 6)
    c.set_source_rgb(0.15, 0.16, 0.19)
    c.fill_preserve()
    c.set_source_rgba(1, 1, 1, 0.30)
    c.set_line_width(1.4)
    c.stroke()
    stick(c, 91, 92, 16.5)
    stick(c, 149, 92, 16.5)
    cross(c, 62, 61, 14)
    four(c, 178, 61, 14, 7.2, [GREY] * 4)
    for x in (84, 156):
        pill(c, x, 39, 4.6, 11, GREY)


def xbox_top(c):
    stick(c, 69, 57, 17)
    stick(c, 146, 90, 17)
    dot(c, 94, 90, 18, (0.09, 0.10, 0.12), 0.22)
    cross(c, 94, 90, 13, (0.26, 0.27, 0.31))
    four(c, 172, 57, 14, 7.4, [GREY] * 4)
    dot(c, 120, 38, 6.4, GREY)
    for x in (106, 134):
        dot(c, x, 57, 3.8, GREY)


def genesis_top(c):
    dot(c, 60, 84, 25, (0.07, 0.08, 0.10), 0.2)
    cross(c, 60, 84, 17, (0.2, 0.21, 0.25))
    for i in range(3):
        dot(c, 154 + i * 20, 98 - i * 8, 8.6, GREY)
        dot(c, 150 + i * 18, 76 - i * 8, 6, GREY)
    pill(c, 120, 64, 20, 8, GREY)


def n64_top(c):
    stick(c, 120, 94, 15)
    cross(c, 62, 70, 16, (0.30, 0.31, 0.35))
    four(c, 182, 60, 12, 6, [(0.93, 0.76, 0.20)] * 4)
    dot(c, 152, 66, 7.4, (0.20, 0.62, 0.40))
    dot(c, 164, 86, 8, (0.22, 0.42, 0.82))
    dot(c, 120, 56, 6, (0.80, 0.22, 0.24))


def snes_top(c):
    c.new_path()
    c.arc(178, 88, 36, 0, 2 * math.pi)
    c.set_source_rgba(0, 0, 0, 0.16)
    c.fill()
    cross(c, 62, 88, 18)
    four(c, 178, 88, 18, 9, [(0.35, 0.47, 0.82), (0.80, 0.27, 0.30), (0.90, 0.74, 0.26), (0.28, 0.62, 0.44)])
    for x in (110, 130):
        pill(c, x, 94, 18, 7, GREY, -0.75)


def nes_top(c):
    rrect(c, 24, 62, 192, 62, 4)
    c.set_source_rgb(*DARK)
    c.fill()
    cross(c, 54, 92, 17, (0.30, 0.31, 0.35))
    rrect(c, 84, 82, 48, 24, 4)
    c.set_source_rgb(0.78, 0.78, 0.80)
    c.fill()
    for x in (97, 119):
        pill(c, x, 94, 15, 7)
    for x in (156, 189):
        rrect(c, x - 13, 80, 26, 26, 4)
        c.set_source_rgb(0.78, 0.78, 0.80)
        c.fill()
        dot(c, x, 93, 10, (0.78, 0.20, 0.22))


def joy_top(left):
    def f(c):
        x = 42
        stick(c, x, 52 if left else 104, 14.5)
        four(c, x, 102 if left else 54, 12.5, 6.2, [GREY] * 4)
        if left:
            rrect(c, 50, 21, 10, 3.6, 1.6)
            c.set_source_rgb(*GREY)
            c.fill()
            rrect(c, 46, 130, 9, 9, 2)
        else:
            rrect(c, 24, 21, 10, 3.6, 1.6)
            c.rectangle(27.2, 17.8, 3.6, 10)
            c.set_source_rgb(*GREY)
            c.fill()
            c.arc(32, 134, 4.6, 0, 2 * math.pi)
        c.set_source_rgb(*GREY)
        c.fill()
    return f


def save(path, w, h, draw):
    s = cairo.ImageSurface(cairo.FORMAT_ARGB32, w, h)
    draw(cairo.Context(s))
    s.write_to_png(path)


CW, CH = 278, 176        # the console between its Joy-Con (they are 164 tall)


def console(c):
    """In one layer: only the Joy-Con have a colour of their own."""
    rrect(c, 0, 6, CW, 164, 3)
    g = cairo.LinearGradient(0, 6, 0, 170)
    g.add_color_stop_rgb(0, 0.17, 0.18, 0.21)
    g.add_color_stop_rgb(1, 0.10, 0.11, 0.13)
    c.set_source(g)
    c.fill_preserve()
    c.clip_preserve()
    c.set_source_rgba(1, 1, 1, 0.34)
    c.set_line_width(5)
    c.stroke()
    c.reset_clip()
    rrect(c, 20, 20, CW - 40, 136, 5)
    g = cairo.LinearGradient(0, 20, CW, 156)
    g.add_color_stop_rgb(0, 0.27, 0.40, 0.72)
    g.add_color_stop_rgb(1, 0.13, 0.17, 0.36)
    c.set_source(g)
    c.fill()
    for i in range(4):
        rrect(c, 38 + i * 53, 66, 43, 43, 8)
        c.set_source_rgba(1, 1, 1, 0.55 if i == 0 else 0.22)
        c.fill()


def make(out, name, w, h, shape, top):
    def body(c):
        c.new_path()
        shape(c)
        g = cairo.LinearGradient(0, 0, 0, h)
        g.add_color_stop_rgb(0.05, 1, 1, 1)
        g.add_color_stop_rgb(0.95, 0.70, 0.70, 0.72)
        c.set_source(g)
        c.fill()

    def over(c):
        # The rim: keeps a black controller visible on the dark panel.
        c.save()
        c.new_path()
        shape(c)
        c.clip_preserve()
        c.set_source_rgba(1, 1, 1, 0.34)
        c.set_line_width(5)
        c.stroke()
        c.restore()
        top(c)

    save(os.path.join(out, name + "_body.png"), w, h, body)
    save(os.path.join(out, name + "_top.png"), w, h, over)


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    make(out, "pro", W, H, pro_shape, pro_top)
    make(out, "nes", W, H, nes_shape, nes_top)
    make(out, "snes", W, H, snes_shape, snes_top)
    make(out, "n64", W, H, n64_shape, n64_top)
    make(out, "genesis", W, H, genesis_shape, genesis_top)
    make(out, "joy_left", JW, JH, joy_shape(True), joy_top(True))
    make(out, "joy_right", JW, JH, joy_shape(False), joy_top(False))
    make(out, "ps4", W, H, ps4_shape, ps4_top)
    make(out, "xbox", W, H, xbox_shape, xbox_top)
    if "console" in sys.argv[2:]:
        save(os.path.join(out, "console.png"), CW, CH, console)


main()
