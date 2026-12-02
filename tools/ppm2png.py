#!/usr/bin/env python3
"""Converts PPM frames (from `make -C tests frames`) to PNG next to them; optional 2x/3x scale.
Usage: tools/ppm2png.py [--scale N] file.ppm ...   (needs Pillow, see W/tools/venv)"""
import sys

from PIL import Image

args = sys.argv[1:]
scale = 1
if args[:1] == ["--scale"]:
    scale, args = int(args[1]), args[2:]
for path in args:
    img = Image.open(path)
    if scale > 1:
        img = img.resize((img.width * scale, img.height * scale), Image.NEAREST)
    out = path.rsplit(".", 1)[0] + ".png"
    img.save(out)
    print("wrote", out)
