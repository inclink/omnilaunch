#!/usr/bin/env python3
"""Heart icons for the Music app and the mini player (Ronda 79), drawn with
cairo: heart.png (outline) and heart_fill.png (filled) at 96 px, and
heart_small.png (filled) at 32 px for the rows (textures have no mipmaps:
a 96 px picture drawn at 16 px would look jagged). White; tinted when drawn."""
import cairocffi as cairo, os, sys

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "romfs", "icons", "cards")

def heart(ctx, s):
    # A heart in the box [0, s]: two arcs and a point at the bottom.
    m = s * 0.5
    ctx.move_to(m, s * 0.86)
    ctx.curve_to(s * 0.18, s * 0.62, s * 0.06, s * 0.46, s * 0.10, s * 0.32)
    ctx.curve_to(s * 0.14, s * 0.16, s * 0.34, s * 0.10, s * 0.44, s * 0.20)
    ctx.curve_to(s * 0.47, s * 0.23, s * 0.49, s * 0.26, m, s * 0.29)
    ctx.curve_to(s * 0.51, s * 0.26, s * 0.53, s * 0.23, s * 0.56, s * 0.20)
    ctx.curve_to(s * 0.66, s * 0.10, s * 0.86, s * 0.16, s * 0.90, s * 0.32)
    ctx.curve_to(s * 0.94, s * 0.46, s * 0.82, s * 0.62, m, s * 0.86)
    ctx.close_path()

def make(name, size, fill):
    surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, size, size)
    ctx = cairo.Context(surf)
    ctx.set_source_rgba(1, 1, 1, 1)
    pad = size * 0.04
    ctx.translate(pad, pad + size * 0.02)
    heart(ctx, size - 2 * pad)
    if fill:
        ctx.fill()
    else:
        ctx.set_line_width(size * 0.075)
        ctx.set_line_join(cairo.LINE_JOIN_ROUND)
        ctx.stroke()
    surf.write_to_png(os.path.join(out, name))

make("heart.png", 96, False)
make("heart_fill.png", 96, True)
make("heart_small.png", 32, True)
