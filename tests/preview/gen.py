#!/usr/bin/env python3
"""Writes the headers the preview build needs: gen.py <gfx dir> <ttf> <output dir>.

One <sheet>.h per .t3s, like tex3ds -H, so that no devkitPro is needed, and
font.h from a TrueType font (preview.sh passes the DejaVu Sans in Freeciv's data).
"""
import pathlib
import re
import sys

from PIL import Image, ImageDraw, ImageFont


def sheet_header(t3s, out):
    lines = [l.strip() for l in t3s.read_text().splitlines()]
    images = [l for l in lines if l and l[0] not in "-#"]
    defines = [
        "#define %s_%s_idx %d" % (t3s.stem, re.sub(r"\W", "_", pathlib.Path(name).stem), i)
        for i, name in enumerate(images)
    ]
    (out / (t3s.stem + ".h")).write_text("#pragma once\n" + "\n".join(defines) + "\n")


def font_header(ttf, out):
    """A grey bitmap font, twice the size of the console's at scale 1."""
    font = ImageFont.truetype(str(ttf), 46)
    height = 60
    widths, offsets, pixels = [], [], []
    for code in range(32, 256):  # Latin-1, for the names of rulers and cities
        # Control characters are never drawn, and Pillow 13 fails on U+0085.
        char = " " if 0x7F <= code < 0xA0 else chr(code)
        width = round(font.getlength(char))
        im = Image.new("L", (max(width, 1), height))
        ImageDraw.Draw(im).text((0, 0), char, font=font, fill=255)
        widths.append(width)
        offsets.append(len(pixels))
        pixels += im.crop((0, 0, width, height)).tobytes()
    cap_top = font.getbbox("H")[1]
    array = lambda values: ",".join(map(str, values))
    (out / "font.h").write_text(
        "#pragma once\n#define FONT_H %d\n#define FONT_CAP_TOP %d\n" % (height, cap_top)
        + "static const unsigned char FONT_W[224] = {%s};\n" % array(widths)
        + "static const int FONT_AT[224] = {%s};\n" % array(offsets)
        + "static const unsigned char FONT_PIXELS[] = {%s};\n" % array(pixels)
    )


gfx, ttf, out = map(pathlib.Path, sys.argv[1:])
for t3s in sorted(gfx.glob("*.t3s")):
    sheet_header(t3s, out)
font_header(ttf, out)
