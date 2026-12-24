#!/usr/bin/env python3
"""Turns the pictures the owner gave (Prisma HOME 2.1) into the menu's art.

    pip install numpy pillow opencv-python-headless
    python3 tools/make_owner_art.py <folder with his pictures> romfs/icons/cards

His pictures stay on his computer: only what comes out of here, reduced, is in
the repository. Names expected in the folder (as he sent them):
  pngegg.png (the console)      pngegg_1.png (two Joy-Con)   pngegg_2.png (grip)
  pngegg_3.png (PS4, black)     pngegg_4.png (Xbox, black)   pngegg_5.png (PS4, white)
  pngegg_6.png (Xbox, blue)     254642.png (USB)             MicroSD-Logo.svg.webp
  icons8-micro-tarjeta-sd-48.png  icons8-logo-usb-48.png     icons8-conector-usb-94.png

A Joy-Con becomes two layers, as make_pad_art.py: `_body` is its own light and
shade without colour, which the menu multiplies by the real colour of the
controller, and `_top` is everything that is black on it.
"""
import os
import sys

import cv2
import numpy as np
from PIL import Image

JW, JH = 84, 176                 # a Joy-Con's canvas; 164 of it is the Joy-Con
CW, CH = 278, 176                # the console without them
# In pngegg.png: the console, and its screen inside it.
BODY = (230, 17, 1195, 585)
SCREEN = (327, 86, 1097, 521)
OLED = 7.0 / 6.2                 # how much bigger the OLED model's screen is


def load(folder, name):
    a = np.asarray(Image.open(os.path.join(folder, name)).convert("RGBA")).astype(np.float32) / 255
    a = a.copy()
    a[..., :3] *= a[..., 3:]     # premultiplied from here on
    return a


def fit(a, w, h):
    return np.clip(cv2.resize(a, (w, h), interpolation=cv2.INTER_AREA if h <= a.shape[0] else cv2.INTER_CUBIC), 0, 1)


def bounds(a):
    ys, xs = np.where(a[..., 3] > 0.02)
    return xs.min(), ys.min(), xs.max() + 1, ys.max() + 1


def crop(a, box=None):
    x0, y0, x1, y1 = box or bounds(a)
    return a[y0:y1, x0:x1]


def on(w, h, a, x, y):
    out = np.zeros((h, w, 4), np.float32)
    out[y:y + a.shape[0], x:x + a.shape[1]] = a
    return out


def save(path, a):
    alpha = a[..., 3:]
    rgb = np.where(alpha > 1e-4, a[..., :3] / np.maximum(alpha, 1e-4), 0)
    # The colour under the transparent edge, so filtering does not darken it.
    Image.fromarray((np.clip(np.concatenate([rgb, alpha], -1), 0, 1) * 255 + 0.5).astype(np.uint8)).save(path)


def white(a):
    """Its shape in white: the menu tints it."""
    return np.repeat(a[..., 3:], 4, -1)


def joycon(a, left):
    """(body, top) of one Joy-Con, premultiplied."""
    alpha = a[..., 3]
    rgb = a[..., :3] / np.maximum(alpha[..., None], 1e-4)
    top, low = rgb.max(-1), rgb.min(-1)
    sat = np.where(top > 0.02, (top - low) / np.maximum(top, 0.02), 0)
    t = np.clip((sat - 0.30) / 0.30, 0, 1)
    mask = t * t * (3 - 2 * t)                           # 1 = coloured plastic
    # Its light: how bright the plastic is; under the buttons, that of around them.
    solid = (mask > 0.98).astype(np.float32) * (alpha > 0.98)
    light = top * solid
    num, den = cv2.GaussianBlur(light, (0, 0), 14), cv2.GaussianBlur(solid, (0, 0), 14)
    around = np.where(den > 1e-3, num / np.maximum(den, 1e-3), 0.9)
    shade = np.where(solid > 0, top, around)
    shade = np.clip(shade / np.percentile(top[solid > 0], 90), 0, 1)
    fall = np.linspace(1.0, 0.86, a.shape[0])[:, None]   # the photo's own is mostly hue
    body = np.repeat((shade * fall * alpha)[..., None], 3, -1)
    body = np.concatenate([body, alpha[..., None]], -1)
    ink = (1 - mask) * alpha
    # What is black there, without the plastic mixed into its edge.
    dark = np.minimum(rgb, 0.92)
    grey = dark.mean(-1, keepdims=True)
    # The letters are white and stay; the rest a little lighter, to be seen on black.
    grey = np.where(grey < 0.5, 0.05 + grey * 1.15, grey)
    # The rim: keeps a black or dark one visible on the dark panels.
    k = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (13, 13))
    inner = cv2.GaussianBlur(cv2.erode((alpha > 0.5).astype(np.float32), k), (0, 0), 1.5)
    rim = np.clip(alpha - inner, 0, 1) * 0.30
    over = np.concatenate([np.repeat(grey, 3, -1) * ink[..., None], ink[..., None]], -1)
    line = np.repeat(rim[..., None], 4, -1)
    return body, line + over * (1 - rim[..., None])


def lit(a, box, k):
    """Prisma on the console's screen: what tells the bigger one from the other."""
    x0, y0, x1, y1 = box
    cx, cy, w, h = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) * k, (y1 - y0) * k
    x0, y0, x1, y1 = (int(round(v)) for v in (cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2))
    ys, xs = np.mgrid[y0:y1, x0:x1]
    t = np.clip(((xs - x0) / w + (ys - y0) / h) / 2, 0, 1)[..., None]
    col = np.array([0.27, 0.42, 0.78]) * (1 - t) + np.array([0.11, 0.15, 0.34]) * t
    side, gap = h * 0.30, h * 0.085
    left = cx - (side * 4 + gap * 3) / 2
    for i in range(4):
        tx, ty = left + i * (side + gap), cy - side / 2
        q = np.maximum(np.abs(xs - tx - side / 2), np.abs(ys - ty - side / 2)) < side / 2
        r = side * 0.2
        dx = np.maximum(np.abs(xs - tx - side / 2) - side / 2 + r, 0)
        dy = np.maximum(np.abs(ys - ty - side / 2) - side / 2 + r, 0)
        q &= dx * dx + dy * dy <= r * r
        m = 0.60 if i == 0 else 0.26
        col = np.where(q[..., None], col * (1 - m) + m, col)
    a = a.copy()
    a[y0:y1, x0:x1, :3] = col
    return a


def main():
    src, out = sys.argv[1], sys.argv[2]
    pads = os.path.join(out, "pads")

    # The Joy-Con: as tall as the drawn ones, the straight side where theirs was
    # (the rail goes under the console).
    two = load(src, "pngegg_1.png")
    half = two.shape[1] // 2
    for name, part, left in (("joy_left", two[:, :half], True), ("joy_right", two[:, half:], False)):
        body, top = joycon(crop(part), left)
        k = 164 / body.shape[0]
        w = int(round(body.shape[1] * k))
        body, top = fit(body, w, 164), fit(top, w, 164)
        rail = int(round(26 * k))
        x = 70 - (w - rail) if left else 14 - rail
        save(os.path.join(pads, name + "_body.png"), on(JW, JH, body, x, 6))
        save(os.path.join(pads, name + "_top.png"), on(JW, JH, top, x, 6))

    # The console, with the screen of the usual model and of the OLED one.
    whole = load(src, "pngegg.png")
    for tail, k in (("", 1.0), ("_oled", OLED)):
        c = lit(whole, SCREEN, k)
        save(os.path.join(pads, "console" + tail + ".png"), on(CW, CH, fit(crop(c, BODY), CW, 166), 0, 4))
        w = crop(c)
        for size, h in (("", 96), ("_small", 40)):
            save(os.path.join(out, "console" + tail + size + ".png"), fit(w, int(round(h * w.shape[1] / w.shape[0])), h))

    # What "Find controllers" shows, one after another.
    for name, file in (("joycon", "pngegg_1.png"), ("grip", "pngegg_2.png"), ("ps4", "pngegg_3.png"),
                       ("xbox", "pngegg_4.png"), ("ps4_white", "pngegg_5.png"), ("xbox_blue", "pngegg_6.png")):
        a = load(src, file)
        if name == "ps4":            # its photo brings a pale shadow under it
            a *= np.clip((a[..., 3:] - 0.80) / 0.18, 0, 1)
        a = crop(a)
        k = min(330 / a.shape[1], 240 / a.shape[0])
        w, h = int(round(a.shape[1] * k)), int(round(a.shape[0] * k))
        save(os.path.join(pads, "find_" + name + ".png"), on(332, 242, fit(a, w, h), (332 - w) // 2, (242 - h) // 2))

    # The marks.
    usb = white(crop(load(src, "254642.png")))
    for name, size in (("usb", 48), ("usb_big", 128)):
        h = int(size * 0.94)
        w = int(round(h * usb.shape[1] / usb.shape[0]))
        save(os.path.join(out, name + ".png"), on(size, size, fit(usb, w, h), (size - w) // 2, (size - h) // 2))
    logo = white(crop(load(src, "MicroSD-Logo.svg.webp")))
    save(os.path.join(out, "microsd_logo.png"), fit(logo, 204, 96))
    # Black with its letters cut out: white here. It lies down; he sent it so.
    card = white(crop(load(src, "icons8-micro-tarjeta-sd-48.png")))
    for name, size in (("microsd", 96), ("microsd_small", 48)):
        w = int(size * 0.96)
        h = int(round(w * card.shape[0] / card.shape[1]))
        save(os.path.join(out, name + ".png"), on(size, size, fit(card, w, h), (size - w) // 2, (size - h) // 2))
    save(os.path.join(out, "usb_logo.png"), crop(load(src, "icons8-logo-usb-48.png")))
    save(os.path.join(out, "usb_color.png"), on(94, 94, crop(load(src, "icons8-conector-usb-94.png")), 20, 5))


main()
