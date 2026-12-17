#!/usr/bin/env python3
"""Converts the simulator's PPM screenshots to PNG with the round 1.75" AMOLED mask and a contact sheet.

Usage: python3 tools/sim_to_png.py sim/out [--sheet sheet.png]
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw


def round_mask(img: Image.Image) -> Image.Image:
    w, h = img.size
    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, w - 1, h - 1), fill=255)
    out = Image.new("RGBA", (w + 40, h + 40), (0, 0, 0, 0))
    bezel = ImageDraw.Draw(out)
    bezel.ellipse((0, 0, w + 39, h + 39), fill=(190, 192, 198, 255))      # aluminium case
    bezel.ellipse((8, 8, w + 31, h + 31), fill=(20, 20, 24, 255))
    out.paste(img, (20, 20), mask)
    return out


def main() -> None:
    src = Path(sys.argv[1] if len(sys.argv) > 1 else "sim/out")
    sheet_path = None
    if "--sheet" in sys.argv:
        sheet_path = Path(sys.argv[sys.argv.index("--sheet") + 1])
    pngs = []
    for ppm in sorted(src.glob("*.ppm")):
        png = ppm.with_suffix(".png")
        round_mask(Image.open(ppm).convert("RGB")).save(png)
        pngs.append(png)
    print(f"{len(pngs)} PNGs in {src}")
    if sheet_path and pngs:
        cols = 4
        tw = 260
        rows = (len(pngs) + cols - 1) // cols
        sheet = Image.new("RGB", (cols * (tw + 16) + 16, rows * (tw + 44) + 16), (14, 14, 18))
        d = ImageDraw.Draw(sheet)
        for i, p in enumerate(pngs):
            im = Image.open(p).resize((tw, tw), Image.LANCZOS)
            x = 16 + (i % cols) * (tw + 16)
            y = 16 + (i // cols) * (tw + 44)
            sheet.paste(im, (x, y), im)
            d.text((x + 6, y + tw + 6), p.stem, fill=(200, 200, 210))
        sheet.save(sheet_path)
        print("sheet:", sheet_path)


if __name__ == "__main__":
    main()
