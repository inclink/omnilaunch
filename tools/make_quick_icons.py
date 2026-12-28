#!/usr/bin/env python3
"""Icons for the tiles of the menu of holding HOME (Ronda 81, parte 3), drawn
with cairo at 96 px, white (tinted when drawn):
  gauge.png     Boost (a speedometer, needle to the top end)
  prisma.png    Prisma HOME itself, in Actualizaciones (Ronda 82)
  bell_off.png  No molestar (the bell, crossed out)
  guide.png     Guía (an open book, 4.1)"""
import cairocffi as cairo, math, os, sys

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "romfs", "icons", "cards")
S = 96


def surface():
    surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, S, S)
    ctx = cairo.Context(surf)
    ctx.set_source_rgba(1, 1, 1, 1)
    ctx.set_line_cap(cairo.LINE_CAP_ROUND)
    ctx.set_line_join(cairo.LINE_JOIN_ROUND)
    return surf, ctx


def rrect(ctx, x, y, w, h, r):
    ctx.new_sub_path()
    ctx.arc(x + w - r, y + r, r, -math.pi / 2, 0)
    ctx.arc(x + w - r, y + h - r, r, 0, math.pi / 2)
    ctx.arc(x + r, y + h - r, r, math.pi / 2, math.pi)
    ctx.arc(x + r, y + r, r, math.pi, 1.5 * math.pi)
    ctx.close_path()


def gauge():
    surf, ctx = surface()
    cx, cy, r = 48, 58, 36
    ctx.set_line_width(9)
    ctx.arc(cx, cy, r, math.radians(150), math.radians(30))
    ctx.stroke()
    # Ticks.
    ctx.set_line_width(5)
    for deg in (180, 225, 270, 315, 360):
        a = math.radians(deg)
        ctx.move_to(cx + math.cos(a) * (r - 13), cy + math.sin(a) * (r - 13))
        ctx.line_to(cx + math.cos(a) * (r - 19), cy + math.sin(a) * (r - 19))
        ctx.stroke()
    # The needle, near the top end.
    a = math.radians(-35)
    ctx.set_line_width(8)
    ctx.move_to(cx, cy)
    ctx.line_to(cx + math.cos(a) * (r - 8), cy + math.sin(a) * (r - 8))
    ctx.stroke()
    ctx.arc(cx, cy, 8, 0, 2 * math.pi)
    ctx.fill()
    surf.write_to_png(os.path.join(out, "gauge.png"))


def guide():
    surf, ctx = surface()
    ctx.set_line_width(7)
    for side in (-1, 1):  # each page, from the spine
        ctx.move_to(48, 28)
        ctx.curve_to(48 + side * 10, 19, 48 + side * 24, 18, 48 + side * 38, 20)
        ctx.line_to(48 + side * 38, 72)
        ctx.curve_to(48 + side * 24, 70, 48 + side * 10, 71, 48, 80)
        ctx.stroke()
    ctx.move_to(48, 28)
    ctx.line_to(48, 80)
    ctx.stroke()
    ctx.set_line_width(5)
    for side in (-1, 1):
        for y in (36, 48):
            ctx.move_to(48 + side * 13, y - 1)
            ctx.line_to(48 + side * 27, y - 3)
            ctx.stroke()
    surf.write_to_png(os.path.join(out, "guide.png"))


def bell_off():
    surf, ctx = surface()
    src = cairo.ImageSurface.create_from_png(os.path.join(out, "bell.png"))
    ctx.set_source_surface(src, 0, 0)
    ctx.paint()
    # Cut a gap along the slash, then draw the slash.
    ctx.set_operator(cairo.OPERATOR_CLEAR)
    ctx.set_line_width(20)
    ctx.move_to(14, 12)
    ctx.line_to(84, 86)
    ctx.stroke()
    ctx.set_operator(cairo.OPERATOR_OVER)
    ctx.set_source_rgba(1, 1, 1, 1)
    ctx.set_line_width(8)
    ctx.move_to(14, 12)
    ctx.line_to(84, 86)
    ctx.stroke()
    surf.write_to_png(os.path.join(out, "bell_off.png"))


def prisma():
    """The tile of Prisma HOME in Actualizaciones: a cut gem on a violet to
    blue square (in color, 192 px)."""
    n = 192
    surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, n, n)
    ctx = cairo.Context(surf)
    g = cairo.LinearGradient(0, 0, n, n)
    g.add_color_stop_rgb(0, 0.55, 0.40, 1.0)
    g.add_color_stop_rgb(1, 0.13, 0.50, 0.98)
    rrect(ctx, 0, 0, n, n, 43)
    ctx.set_source(g)
    ctx.fill()
    top, left, right, bottom, mid = (96, 38), (44, 82), (148, 82), (96, 156), (96, 92)
    for pts, a in (((top, left, mid), 0.95), ((top, right, mid), 0.72), ((left, bottom, mid), 0.62), ((right, bottom, mid), 0.42)):
        ctx.move_to(*pts[0])
        for q in pts[1:]:
            ctx.line_to(*q)
        ctx.close_path()
        ctx.set_source_rgba(1, 1, 1, a)
        ctx.fill()
    surf.write_to_png(os.path.join(out, "prisma.png"))


guide()
gauge()
bell_off()
prisma()
