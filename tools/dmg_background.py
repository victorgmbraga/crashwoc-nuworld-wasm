#!/usr/bin/env python3
"""The disk image's window picture, in the trailers' Shard Cut look: the headline in Anybody, Finder's two labels
standing on plates (Finder writes them in black, in Dark Mode too) and a shard from NuWorld to Applications. The icons
sit where package.py puts them.

    python tools/dmg_background.py    # needs Pillow; writes assets/branding/dmg-background.png and its @2x
"""
from __future__ import annotations

import json
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont
from PIL.PngImagePlugin import PngInfo

sys.path.insert(0, str(Path(__file__).resolve().parent))
import package  # noqa: E402
import title_logo  # noqa: E402

VOID, INK, DIM, SPACE = "#05060F", "#F3F5FF", "#8F98BD", "#B0FF2E"  # the website's void, ink, dim, space
FONT = package.REPO / "assets/branding/fonts/Anybody-Italic.ttf"
HEADLINE = ("DRAG TO INSTALL", 117, 76, 31)           # text, left, baseline, size (points), or None
LABEL = 84                                            # a label's middle under its icon (Finder on macOS 26)
PLATES = {package.APP: (116, SPACE), "Applications": (124, DIM)}  # width (NuWorld.app fits), colour
PLATE_H = 30
BLADE = [(0.0, 0.42), (0.03, -0.50), (1.0, -0.18), (0.80, 0.50)]  # a shard: tail at 0, tip at 1, height +-0.5
ARROW = (72, 92, 8, 14)                               # past NuWorld, short of Applications, rise, thickness
SUPER = 4                                             # drawn this much larger, then scaled down
# the website's background: single shards of the mark drifting, faint
DRIFT = [  # shard (svg order), centre, size, turn (degrees), opacity
    (7, (606, 52), 50, 20, 0.16), (9, (612, 268), 56, 160, 0.14), (3, (52, 286), 48, -15, 0.15),
]


def plate(cx, cy, w):
    """The website's button plate: the top rising to the right, the right edge leaning back (in em of its type)."""
    em = PLATE_H / 1.58  # .36em over the type, .22em under it: the type's middle sits .07em low
    cx, cy = cx + 0.065 * em, cy - 0.07 * em
    x0, x1, y0, y1 = cx - w / 2, cx + w / 2, cy - PLATE_H / 2, cy + PLATE_H / 2
    return [(x0, y1), (x0 + 0.16 * em, y0 + 0.2 * em), (x1, y0), (x1 - 0.42 * em, y1)]


def blade(x0, y0, x1, y1, thickness):
    length = math.hypot(x1 - x0, y1 - y0)
    ux, uy = (x1 - x0) / length, (y1 - y0) / length
    return [(x0 + ux * bx * length - uy * by * thickness, y0 + uy * bx * length + ux * by * thickness)
            for bx, by in BLADE]


def drift(width, height, k):
    """The drifting shards on their own layer, to lay over the ground."""
    layer = Image.new("RGBA", (width * k, height * k), (0, 0, 0, 0))
    shards = title_logo.shards(package.REPO / "assets/branding/nuworld-icon.svg")
    for i, (cx, cy), size, turn, opacity in DRIFT:
        _, colour, pts = shards[i]
        mx, my = sum(x for x, _ in pts) / 4, sum(y for _, y in pts) / 4
        extent = max(max(x for x, _ in pts) - min(x for x, _ in pts), max(y for _, y in pts) - min(y for _, y in pts))
        a, f = math.radians(turn), size / extent
        one = Image.new("RGBA", layer.size, (0, 0, 0, 0))
        ImageDraw.Draw(one).polygon([((cx + f * ((x - mx) * math.cos(a) - (y - my) * math.sin(a))) * k,
                                      (cy + f * ((x - mx) * math.sin(a) + (y - my) * math.cos(a))) * k)
                                     for x, y in pts], fill=(*colour, round(255 * opacity)))
        layer.alpha_composite(one)
    return layer


def picture(scale: int) -> Image.Image:
    k = scale * SUPER
    width, height = package.DMG_WINDOW
    im = Image.new("RGBA", (width * k, height * k), VOID)
    im.alpha_composite(drift(width, height, k))
    d = ImageDraw.Draw(im)

    def poly(points, colour):
        d.polygon([(x * k, y * k) for x, y in points], fill=colour)

    if HEADLINE:
        text, x, baseline, size = HEADLINE
        font = ImageFont.truetype(str(FONT), size * k)
        font.set_variation_by_axes([150, 900])  # Width, Weight: the end cards' expanded black
        d.text((x * k, baseline * k), text, font=font, fill=INK, anchor="ls")
    for name, (w, colour) in PLATES.items():
        ix, iy = package.DMG_ICONS[name]
        poly(plate(ix, iy + LABEL, w), colour)
    (ax, ay), (bx, by) = package.DMG_ICONS[package.APP], package.DMG_ICONS["Applications"]
    past, short, rise, thick = ARROW
    poly(blade(ax + past, ay + rise / 2, bx - short, by - rise / 2, thick), SPACE)
    return im.convert("RGB").resize((width * scale, height * scale), Image.LANCZOS)


def main() -> int:
    out = package.REPO / package.DMG_BACKGROUND
    drawn = PngInfo()  # tests/test_package.py compares it with package.py's layout
    drawn.add_text(package.DMG_DRAWN, json.dumps(package.dmg_layout()))
    for scale, path in ((2, out.with_name(out.stem + "@2x.png")), (1, out)):
        picture(scale).save(path, pnginfo=drawn)
        print(path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
