#!/usr/bin/env python3
"""Icons for the tiles of the menu of holding HOME (Ronda 81, parte 3), drawn
with cairo at 96 px, white (tinted when drawn):
  gauge.png     Boost (a speedometer, needle to the top end)
  dock_hand.png Base en mano (the console in the hands, with the TV's waves)
  bell_off.png  No molestar (the bell, crossed out)"""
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


def dock_hand():
    surf, ctx = surface()
    # The console: a screen between two Joy-Con.
    x, y, w, h = 8, 44, 80, 40
    rrect(ctx, x, y, 16, h, 8)
    ctx.fill()
    rrect(ctx, x + w - 16, y, 16, h, 8)
    ctx.fill()
    ctx.set_line_width(6)
    ctx.rectangle(x + 21, y + 3, w - 42, h - 6)
    ctx.stroke()
    # The TV's picture going out of it: two waves above.
    ctx.set_line_width(7)
    for rad in (18, 32):
        ctx.arc(48, 40, rad, math.radians(235), math.radians(305))
        ctx.stroke()
    surf.write_to_png(os.path.join(out, "dock_hand.png"))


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


gauge()
dock_hand()
bell_off()
