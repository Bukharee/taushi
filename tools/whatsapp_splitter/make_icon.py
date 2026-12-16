#!/usr/bin/env python3
"""Draw the app icon and write a macOS .icns file."""

import os
import shutil
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw, ImageFilter


def lerp(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def rounded_mask(size, box, radius):
    mask = Image.new("L", (size, size), 0)
    draw = ImageDraw.Draw(mask)
    draw.rounded_rectangle(box, radius=radius, fill=255)
    return mask


def make_master(size=1024):
    scale = size / 1024.0

    def p(value):
        return int(round(value * scale))

    # Rounded square with a vertical green gradient.
    top = (37, 211, 102)
    bottom = (8, 128, 88)
    gradient = Image.new("RGB", (1, size))
    for y in range(size):
        gradient.putpixel((0, y), lerp(top, bottom, y / max(1, size - 1)))
    gradient = gradient.resize((size, size))
    master = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    outer_mask = rounded_mask(size, (0, 0, size - 1, size - 1), p(232))
    master.paste(gradient, (0, 0), outer_mask)

    # Subtle inner highlight along the top edge.
    highlight = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    hdraw = ImageDraw.Draw(highlight)
    hdraw.rounded_rectangle(
        (p(14), p(14), size - 1 - p(14), size - 1 - p(14)),
        radius=p(220),
        outline=(255, 255, 255, 46),
        width=p(8),
    )
    master = Image.alpha_composite(master, highlight)

    # Two white "clip" cards with a soft shadow, each with a play triangle.
    cards = [(172, 324, 464, 696), (560, 324, 852, 696)]
    shadow = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    sdraw = ImageDraw.Draw(shadow)
    for x0, y0, x1, y1 in cards:
        sdraw.rounded_rectangle(
            (p(x0), p(y0 + 18), p(x1), p(y1 + 18)),
            radius=p(58),
            fill=(0, 56, 38, 110),
        )
    shadow = shadow.filter(ImageFilter.GaussianBlur(p(22)))
    master = Image.alpha_composite(master, shadow)

    card_layer = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    cdraw = ImageDraw.Draw(card_layer)
    for x0, y0, x1, y1 in cards:
        cdraw.rounded_rectangle(
            (p(x0), p(y0), p(x1), p(y1)), radius=p(58), fill=(250, 253, 251, 255)
        )
    master = Image.alpha_composite(master, card_layer)

    # Green play triangles inside the two cards.
    play = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    pdraw = ImageDraw.Draw(play)
    for x0, y0, x1, y1 in cards:
        cx = (x0 + x1) / 2.0
        cy = (y0 + y1) / 2.0
        triangle = [
            (p(cx - 48), p(cy - 68)),
            (p(cx - 48), p(cy + 68)),
            (p(cx + 66), p(cy)),
        ]
        pdraw.polygon(triangle, fill=(12, 152, 92, 255))
    master = Image.alpha_composite(master, play)
    return master


def main():
    if len(sys.argv) != 2:
        print("usage: make_icon.py <output.icns>", file=sys.stderr)
        return 2
    output = sys.argv[1]
    master = make_master(1024)
    temp_dir = tempfile.mkdtemp(prefix="wa_icon_")
    try:
        iconset = os.path.join(temp_dir, "AppIcon.iconset")
        os.makedirs(iconset)
        sizes = [
            (16, "icon_16x16.png"),
            (32, "icon_16x16@2x.png"),
            (32, "icon_32x32.png"),
            (64, "icon_32x32@2x.png"),
            (128, "icon_128x128.png"),
            (256, "icon_128x128@2x.png"),
            (256, "icon_256x256.png"),
            (512, "icon_256x256@2x.png"),
            (512, "icon_512x512.png"),
            (1024, "icon_512x512@2x.png"),
        ]
        for size, name in sizes:
            master.resize((size, size), Image.LANCZOS).save(
                os.path.join(iconset, name)
            )
        subprocess.run(["iconutil", "-c", "icns", iconset, "-o", output], check=True)
    finally:
        shutil.rmtree(temp_dir, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
