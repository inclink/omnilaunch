#!/usr/bin/env python3
"""Turns the pictures the owner gave (Prisma HOME 2.1) into the menu's art.

    pip install numpy pillow opencv-python-headless
    python3 tools/make_owner_art.py <folder with his pictures> romfs/icons/cards

His pictures stay on his computer: only what comes out of here, reduced, is in
the repository. Names expected in the folder (as he sent them):
  pngegg.png (the console)      254642.png (USB)             MicroSD-Logo.svg.webp
  icons8-micro-tarjeta-sd-48.png  icons8-logo-usb-48.png     icons8-conector-usb-94.png

The controllers are all drawn by make_pad_art.py since Prisma HOME 2.2, so they
look like one family.
"""
import os
import sys

import cv2
import numpy as np
from PIL import Image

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

    # The console, with the screen of the usual model and of the OLED one.
    whole = load(src, "pngegg.png")
    for tail, k in (("", 1.0), ("_oled", OLED)):
        c = lit(whole, SCREEN, k)
        save(os.path.join(pads, "console" + tail + ".png"), on(CW, CH, fit(crop(c, BODY), CW, 166), 0, 4))
        w = crop(c)
        for size, h in (("", 96), ("_small", 40)):
            save(os.path.join(out, "console" + tail + size + ".png"), fit(w, int(round(h * w.shape[1] / w.shape[0])), h))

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
