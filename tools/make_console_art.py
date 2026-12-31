#!/usr/bin/env python3
"""Turns the console pictures and logos the owner gave (Prisma HOME 4.3) into the
menu's art. His pictures stay on his computer: only the reduced ones are here.

    pip install pillow numpy
    python3 tools/make_console_art.py <his folder "Imagenes"> romfs/icons

  cards/tour/<console>.png   the console alone, for the welcome and the Guide
  consoles/<system>.png      square, 256 px: a ROM without a cover of its own, and
                             the welcome's emulators. A logo or the console on a ground.
"""
import os
import sys

import numpy as np
from PIL import Image

src, out = sys.argv[1], sys.argv[2]
EMU, NATIVE, PORTS, LOGOS = (os.path.join(src, p) for p in ("Consolas/Consolas emulacion", "Consolas/Consolas juegos nativos", "Consolas/Consolas de port nativos", "Logos"))
NAVY = ((38, 52, 90), (24, 34, 63))


def load(folder, name):
    return Image.open(os.path.join(folder, name)).convert("RGBA")


def trim(im):
    a = np.asarray(im)[..., 3] > 12
    ys, xs = np.where(a)
    return im.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))


def reduce(im, w, h):
    """Premultiplied, so that what is see-through does not stain the edges."""
    k = min(w / im.width, h / im.height)
    a = np.asarray(im).astype(np.float32)
    a[..., :3] *= a[..., 3:] / 255
    size = (max(1, round(im.width * k)), max(1, round(im.height * k)))
    chans = [np.asarray(Image.fromarray(a[..., c]).resize(size, Image.LANCZOS)) for c in range(4)]
    b = np.stack(chans, -1).clip(0, 255)
    b[..., :3] = np.where(b[..., 3:] > 0, b[..., :3] * 255 / np.maximum(b[..., 3:], 1), 0)
    return Image.fromarray(b.clip(0, 255).round().astype(np.uint8), "RGBA")


def save(im, name):
    path = os.path.join(out, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    im.save(path, optimize=True)


def alone(folder, name, to, w, h):
    save(reduce(trim(load(folder, name)), w, h), f"cards/tour/{to}.png")


def square(im, ground, to, part=0.80):
    top, low = ground if isinstance(ground[0], tuple) else (ground, ground)
    k = np.linspace(0, 1, 256)[:, None, None]
    base = (np.array(top) * (1 - k) + np.array(low) * k) * np.ones((1, 256, 1))
    tile = Image.fromarray(base.round().astype(np.uint8), "RGB").convert("RGBA")
    pic = reduce(im, 256 * part, 256 * part)
    tile.alpha_composite(pic, ((256 - pic.width) // 2, (256 - pic.height) // 2))
    if to != "neogeo":  # its games are in Arcade
        save(tile.convert("RGB"), f"consoles/{to}.png")
    save(tile.convert("RGB").resize((132, 132), Image.LANCZOS), f"cards/tour/emu_{to}.png")


def ink(im, dark):
    """A logo on a plain ground, cut to what is drawn."""
    a = np.asarray(im.convert("RGB")).astype(int)
    on = (a.max(-1) > 40) if dark else (a.min(-1) < 215)
    on[:3], on[-6:], on[:, :3], on[:, -3:] = False, False, False, False  # the edge of a screenshot
    ys, xs = np.where(on)
    return im.crop((max(0, xs.min() - 2), max(0, ys.min() - 2), xs.max() + 3, ys.max() + 3))


alone(NATIVE, "Vita.webp", "vita", 560, 330)
alone(NATIVE, "pngegg (10).png", "3ds", 420, 400)
for name, to in {"GameCube.png": "gamecube", "Playstation 2.png": "ps2", "Wiiu.png": "wiiu", "Xbox-360.png": "xbox360", "wii.png": "wii"}.items():
    alone(PORTS, name, to, 380, 330)
# Small ones for the little drawings: textures have no mipmaps.
alone(NATIVE, "Vita.webp", "vita_small", 210, 120)
alone(EMU, "Super Nintendo.png", "snes_small", 90, 64)

square(trim(load(EMU, "Super Nintendo.png")), NAVY, "snes")
square(trim(load(EMU, "Nintendo NEs.png")), NAVY, "nes", 0.86)
square(trim(load(EMU, "GameBoy.png")), NAVY, "game_boy", 0.84)
square(trim(load(EMU, "Sega-Genesis.png")), NAVY, "genesis", 0.88)
square(trim(load(EMU, "Nintendo DS.png")), ((74, 92, 140), (44, 58, 98)), "nintendo_ds")
square(trim(load(NATIVE, "pngegg (10).png")), ((74, 92, 140), (44, 58, 98)), "nintendo_3ds", 0.84)
square(trim(load(PORTS, "GameCube.png")), NAVY, "gamecube", 0.88)
square(trim(load(NATIVE, "Vita.webp")), NAVY, "psvita", 0.88)
square(ink(load(EMU, "mame_arcade_logo_by_modelsandsprites_d8cb3db-fullview.jpg"), True), (0, 0, 0), "arcade", 0.92)
square(ink(load(LOGOS, "images (1).png"), True), (0, 0, 0), "psp", 0.78)
square(ink(load(LOGOS, "captura-de-pantalla-2026-01-04-132140.png"), True), (0, 0, 0), "ps2", 0.80)
square(ink(load(LOGOS, "images.png"), False), (255, 255, 255), "psx", 0.74)
square(trim(load(LOGOS, "pngegg (8).png")), (255, 255, 255), "nintendo_64", 0.70)
square(trim(load(LOGOS, "toppng.com-source-nintendo-game-boy-advance-logo-601x218.png")), (255, 255, 255), "gameboy_advance", 0.84)
square(trim(load(EMU, "Neo_Geo_logo.png")), (0, 0, 0), "neogeo", 0.88)
