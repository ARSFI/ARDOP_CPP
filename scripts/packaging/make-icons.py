#!/usr/bin/env python3
"""The app icon, redrawn from ARDOP_Win's ARDOP.ico (1.0.2.9, 32x32).

The original, on its 32x32 grid: "ARDOP" in yellow across the top, a
constellation (four yellow points on a red crosshair) at the bottom left,
"Win" in cyan at the right, and a waterfall strip (blue noise, green tuning
lines, a red 1500 Hz line) at the bottom right.  This keeps that grid and
those colours: at 16 and 32 pixels it draws the grid's pixels, as the
original does; larger, the same parts as smooth shapes on a rounded tile.
The cyan word is "CPP" (ARDOP_Win -> ARDOP_CPP); --variant 2 puts a "2"
there instead, for ARDOP 2.

Writes, into the output folder (default packaging/icons):
  ardop-tnc.icns      macOS bundle icon (16-1024, Apple's tile and margin)
  ardop-tnc.ico       Windows: ardop-gui.exe and the ARDOP_Win.exe launcher
  ardop-tnc.png       Linux (256x256): the AppImage and the window icon
  ardop-tnc-1024.png  a preview, full size
With --variant 2 the files are named ardop2-tnc.*.

Needs Python 3 and Pillow, and on macOS uses iconutil for the .icns (all
sizes; Pillow's leaves out the 16 and 32 pixel ones).  The build uses the
committed files, so only whoever changes the icon needs to run this.
"""

import argparse
import pathlib
import random
import shutil
import subprocess
import tempfile

from PIL import Image, ImageDraw, ImageFilter

GRID = 32

# The original's colours.
BLACK = (0, 0, 0)
YELLOW = (255, 255, 0)
PALE_YELLOW = (255, 255, 142)
RED = (255, 0, 0)
CYAN = (72, 255, 255)
LIGHT_CYAN = (107, 255, 255)
SKY = (72, 184, 255)
BLUE = (74, 121, 255)
NAVY = (72, 72, 255)
GREEN = (72, 255, 72)

# "ARDOP", rows 1-10 of the original, columns 1-25 (copied pixel for pixel).
ARDOP = [
    "..Y...YYYY.YYY...YY..YYY.",
    "..Y...Y..Y.Y..Y.Y..Y.Y..Y",
    ".Y.Y..Y..Y.Y..Y.Y..Y.Y..Y",
    ".Y.Y..Y..Y.Y..Y.Y..Y.Y..Y",
    ".Y.Y..Y.YY.Y..Y.Y..Y.Y..Y",
    ".Y.Y..Y.Y..Y..Y.Y..Y.YYY.",
    ".Y.Y..Y.Y..Y..Y.Y..Y.Y...",
    "YYYYY.Y.Y..Y..Y.Y..Y.Y...",
    "Y...Y.Y..Y.Y..Y.Y..Y.Y...",
    "Y...Y.Y..Y.YYY...YY..Y...",
]
ARDOP_AT = (1, 1)

# The cyan word, in the place and size of the original's "Win" (rows 13-18).
CPP = [
    ".cc..cc...cc.",
    "c...c..c.c..c",
    "c...c..c.c..c",
    "c...ccc..ccc.",
    "c...c....c...",
    ".cc.c....c...",
]
TWO = [
    ".ccc.",
    "c...c",
    "...c.",
    "..c..",
    ".c...",
    "ccccc",
]


def word_at(variant):
    return (TWO, (23, 13)) if variant == "2" else (CPP, (18, 13))


# The waterfall strip: columns 16-29, rows 22-30.  Each column's colours, as
# in the original: noise, a green tuning line each side, red at 1500 Hz.
WATERFALL_X, WATERFALL_Y, WATERFALL_W, WATERFALL_H = 16, 22, 14, 9
WATERFALL_COLUMNS = ["noise", "noise", "noise", "green", "noise", "cyan", "red", "red",
                     "cyan", "noise", "green", "noise", "noise", "noise"]
NOISE = [SKY, SKY, BLUE, BLUE, NAVY, LIGHT_CYAN, SKY]

# The constellation: the crosshair's centre and the four points (two pixels
# each in the original, diagonal).
CROSS_X, CROSS_Y = 6, 19
CROSS_HALF_W, CROSS_HALF_H = 5, 5
POINTS = [(-4, -4.5), (4, -4.5), (-4, 4.5), (4, 4.5)]


def waterfall_colours(seed=1500):
    rng = random.Random(seed)
    cells = {}
    for i, kind in enumerate(WATERFALL_COLUMNS):
        for row in range(WATERFALL_H):
            if kind == "noise":
                colour = rng.choice(NOISE)
            elif kind == "green":
                colour = GREEN
            elif kind == "red":
                colour = RED
            else:
                colour = rng.choice([CYAN, LIGHT_CYAN])
            cells[(WATERFALL_X + i, WATERFALL_Y + row)] = colour
    return cells


def pixel_icon(variant):
    """The 32x32 grid, pixel for pixel: the 16 and 32 pixel sizes."""
    img = Image.new("RGBA", (GRID, GRID), BLACK + (255,))
    px = img.load()
    ax, ay = ARDOP_AT
    for r, line in enumerate(ARDOP):
        for c, ch in enumerate(line):
            if ch == "Y":
                px[ax + c, ay + r] = YELLOW + (255,)
    glyphs, (wx, wy) = word_at(variant)
    for r, line in enumerate(glyphs):
        for c, ch in enumerate(line):
            if ch == "c":
                px[wx + c, wy + r] = CYAN + (255,)
    for y in range(CROSS_Y - CROSS_HALF_H, CROSS_Y + CROSS_HALF_H + 1):
        px[CROSS_X, y] = RED + (255,)
    for x in range(CROSS_X - CROSS_HALF_W, CROSS_X + CROSS_HALF_W + 1):
        px[x, CROSS_Y] = RED + (255,)
    for dx, dy in POINTS:
        x, y = int(CROSS_X + dx - 0.5), int(CROSS_Y + dy - 0.5)
        for ox, oy in ((0, 0), (1, 0), (0, 1), (1, 1)):
            px[x + ox, y + oy] = PALE_YELLOW + (255,)
    for (x, y), colour in waterfall_colours().items():
        px[x, y] = colour + (255,)
    return img


def rounded_mask(size, box, radius):
    mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(mask).rounded_rectangle(box, radius=radius, fill=255)
    return mask


def smooth_icon(size, variant, macos):
    """The same parts drawn smoothly on a tile, at 4x and scaled down."""
    ss = 4
    big = size * ss
    if macos:
        # Apple's grid: an 824/1024 tile, 100 in from each edge, corner 185.
        inset, radius = round(big * 100 / 1024), round(big * 185.4 / 1024)
    else:
        inset, radius = round(big * 0.03), round(big * 0.18)
    tile = (inset, inset, big - inset - 1, big - inset - 1)
    tile_size = big - 2 * inset

    img = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    if macos:
        shadow = Image.new("RGBA", (big, big), (0, 0, 0, 0))
        drop = round(big * 10 / 1024)
        ImageDraw.Draw(shadow).rounded_rectangle(
            (tile[0], tile[1] + drop, tile[2], tile[3] + drop), radius=radius, fill=(0, 0, 0, 110))
        img = Image.alpha_composite(img, shadow.filter(ImageFilter.GaussianBlur(big * 12 / 1024)))

    # The tile: near black, a little lighter at the top.
    face = Image.new("RGBA", (big, big), (0, 0, 0, 255))
    fd = ImageDraw.Draw(face)
    for y in range(tile[1], tile[3] + 1):
        t = (y - tile[1]) / tile_size
        v = round(26 * (1 - t) + 4 * t)
        fd.line((tile[0], y, tile[2], y), fill=(v, v + 2, v + 6, 255))

    # The 32x32 grid's cells on the tile, with a margin of one cell.
    margin = tile_size * 0.06
    cell = (tile_size - 2 * margin) / GRID
    ox, oy = tile[0] + margin, tile[1] + margin

    def box(x, y, w=1.0, h=1.0, grow=0.0):
        return (ox + (x - grow) * cell, oy + (y - grow) * cell,
                ox + (x + w + grow) * cell - 1, oy + (y + h + grow) * cell - 1)

    d = ImageDraw.Draw(face)

    # Glow under the lettering.
    glow = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)

    def letters(lines, at, colour, mark):
        x0, y0 = at
        for r, line in enumerate(lines):
            for c, ch in enumerate(line):
                if ch == mark:
                    d.rectangle(box(x0 + c, y0 + r, grow=0.02), fill=colour + (255,))
                    gd.rectangle(box(x0 + c, y0 + r, grow=0.35), fill=colour + (90,))

    letters(ARDOP, ARDOP_AT, YELLOW, "Y")
    glyphs, at = word_at(variant)
    letters(glyphs, at, CYAN, "c")

    # The constellation: crosshair and four round points.
    t = 0.5  # half the line width, in cells
    d.rounded_rectangle(box(CROSS_X + 0.5 - t, CROSS_Y - CROSS_HALF_H, 2 * t, 2 * CROSS_HALF_H + 1),
                        radius=cell * 0.25, fill=RED + (255,))
    d.rounded_rectangle(box(CROSS_X - CROSS_HALF_W, CROSS_Y + 0.5 - t, 2 * CROSS_HALF_W + 1, 2 * t),
                        radius=cell * 0.25, fill=RED + (255,))
    for dx, dy in POINTS:
        cx, cy = CROSS_X + 0.5 + dx, CROSS_Y + 0.5 + dy
        r = 1.05
        gd.ellipse(box(cx - r, cy - r, 2 * r, 2 * r, grow=0.6), fill=YELLOW + (110,))
        d.ellipse(box(cx - r, cy - r, 2 * r, 2 * r), fill=PALE_YELLOW + (255,))

    # The waterfall strip, in a rounded frame.
    frame = box(WATERFALL_X, WATERFALL_Y, WATERFALL_W, WATERFALL_H, grow=0.25)
    d.rounded_rectangle(frame, radius=cell * 0.6, fill=(10, 14, 30, 255))
    strip = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    sd = ImageDraw.Draw(strip)
    for (x, y), colour in waterfall_colours().items():
        sd.rectangle(box(x, y, grow=0.01), fill=colour + (255,))
    strip_mask = rounded_mask(big, box(WATERFALL_X, WATERFALL_Y, WATERFALL_W, WATERFALL_H), cell * 0.45)
    face.paste(strip, (0, 0), Image.composite(strip, Image.new("RGBA", (big, big)), strip_mask).getchannel("A"))

    glow = glow.filter(ImageFilter.GaussianBlur(cell * 0.45))
    face = Image.alpha_composite(face, glow)
    # Lettering again over its glow, crisp.
    d = ImageDraw.Draw(face)
    for lines, at_, colour, mark in ((ARDOP, ARDOP_AT, YELLOW, "Y"), (glyphs, at, CYAN, "c")):
        x0, y0 = at_
        for r, line in enumerate(lines):
            for c, ch in enumerate(line):
                if ch == mark:
                    d.rectangle(box(x0 + c, y0 + r, grow=0.02), fill=colour + (255,))

    # A faint edge.
    ImageDraw.Draw(face).rounded_rectangle(tile, radius=radius, outline=(70, 76, 90, 255),
                                           width=max(1, round(big / 256)))
    img.paste(face, (0, 0), rounded_mask(big, tile, radius))
    return img.resize((size, size), Image.LANCZOS)


def icon(size, variant, macos):
    if size <= GRID:
        img = pixel_icon(variant)
        return img if size == GRID else img.resize((size, size), Image.LANCZOS)
    return smooth_icon(size, variant, macos)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--variant", choices=["1", "2"], default="1", help="2: ARDOP 2's icon")
    parser.add_argument("--out", type=pathlib.Path,
                        default=pathlib.Path(__file__).resolve().parents[2] / "packaging" / "icons")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    name = "ardop2-tnc" if args.variant == "2" else "ardop-tnc"

    mac = {s: icon(s, args.variant, macos=True) for s in (16, 32, 64, 128, 256, 512, 1024)}
    mac[1024].save(args.out / f"{name}-1024.png")
    if shutil.which("iconutil"):
        # Apple's tool writes every size, the 16 and 32 pixel 1x ones too
        # (Pillow leaves those out, and macOS would scale the 64 down).
        with tempfile.TemporaryDirectory() as tmp:
            iconset = pathlib.Path(tmp) / f"{name}.iconset"
            iconset.mkdir()
            for points in (16, 32, 128, 256, 512):
                mac[points].save(iconset / f"icon_{points}x{points}.png")
                mac[2 * points].save(iconset / f"icon_{points}x{points}@2x.png")
            subprocess.run(["iconutil", "-c", "icns", "-o", str(args.out / f"{name}.icns"), str(iconset)],
                           check=True)
    else:
        mac[1024].save(args.out / f"{name}.icns", append_images=[mac[s] for s in (16, 32, 64, 128, 256, 512)])

    win = {s: icon(s, args.variant, macos=False) for s in (16, 24, 32, 48, 64, 128, 256)}
    win[256].save(args.out / f"{name}.ico", sizes=[(s, s) for s in win],
                  append_images=[win[s] for s in win if s != 256])
    win[256].save(args.out / f"{name}.png")
    for f in sorted(args.out.glob(f"{name}*")):
        print(f)


if __name__ == "__main__":
    main()
