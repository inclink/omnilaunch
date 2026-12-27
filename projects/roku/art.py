#!/usr/bin/env python3
# The channel's icons and first screen: a TV and, under it, the console's other screen.
import cairocffi as c, os, math
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), "channel", "images")
def box(x, X, Y, W, H, r):
    x.new_sub_path()
    for cx, cy, a in ((X+W-r, Y+r, -90), (X+W-r, Y+H-r, 0), (X+r, Y+H-r, 90), (X+r, Y+r, 180)):
        x.arc(cx, cy, r, math.radians(a), math.radians(a+90))
    x.close_path()
def draw(name, w, h, unit, words):
    s = c.ImageSurface(c.FORMAT_RGB24, w, h); x = c.Context(s)
    g = c.LinearGradient(0, 0, w, h); g.add_color_stop_rgb(0, .23, .12, .47); g.add_color_stop_rgb(1, .055, .043, .12)
    x.set_source(g); x.paint()
    x.translate(w/2, h/2 - (unit*.12 if words else unit*.10)); x.scale(unit, unit)
    def lit(X, Y, W, H, r, a, b):
        g = c.LinearGradient(X, Y, X+W, Y+H); g.add_color_stop_rgb(0, *a); g.add_color_stop_rgb(1, *b)
        x.set_source(g); box(x, X, Y, W, H, r); x.fill()
    lit(-.62, -.56, 1.24, .74, .07, (.93, .91, 1), (.72, .68, .92))
    lit(-.55, -.49, 1.10, .60, .03, (.36, .62, 1), (.93, .36, .74))
    lit(-.27, .28, .54, .36, .05, (.93, .91, 1), (.72, .68, .92))
    lit(-.22, .33, .44, .26, .02, (1, .72, .34), (.93, .36, .74))
    if words:
        x.select_font_face("sans-serif", c.FONT_SLANT_NORMAL, c.FONT_WEIGHT_BOLD); x.set_font_size(.2)
        e = x.text_extents("Prisma DS"); x.set_source_rgb(1, 1, 1); x.move_to(-e[2]/2 - e[0], .93); x.show_text("Prisma DS")
    s.write_to_png(os.path.join(D, name))
draw("icon_hd.png", 290, 218, 135, False); draw("icon_fhd.png", 540, 405, 250, False)
draw("splash_hd.png", 1280, 720, 260, True); draw("splash_fhd.png", 1920, 1080, 390, True)

# What is said while the game waits: a wave, HOME and closed.
def sign(name, size, paint):
    s = c.ImageSurface(c.FORMAT_ARGB32, size, size); x = c.Context(s)
    g = c.LinearGradient(size*.2, size*.2, size*.8, size*.8); g.add_color_stop_rgb(0, .36, .62, 1); g.add_color_stop_rgb(1, .93, .36, .74)
    x.set_source(g); x.set_line_join(c.LINE_JOIN_ROUND); x.set_line_cap(c.LINE_CAP_ROUND); paint(x)
    s.write_to_png(os.path.join(D, name))
def ring(x): x.set_line_width(5); x.arc(128, 128, 122, 0, 2*math.pi); x.stroke()
def house(x):
    for i, (a, b) in enumerate(((80, 30), (134, 78), (120, 78), (120, 128), (94, 128), (94, 98), (66, 98), (66, 128), (40, 128), (40, 78), (26, 78))):
        (x.line_to if i else x.move_to)(a, b)
    x.close_path(); x.set_line_width(8); x.stroke_preserve(); x.fill()
def off(x):
    x.set_line_width(14); x.arc(80, 84, 46, math.radians(-50), math.radians(230)); x.stroke(); x.move_to(80, 24); x.line_to(80, 78); x.stroke()
sign("ring.png", 256, ring); sign("home.png", 160, house); sign("off.png", 160, off)
