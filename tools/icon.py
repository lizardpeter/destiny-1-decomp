#!/usr/bin/env python3
"""The program's icon: builds native/res/icon.ico from its SVG sources, and checks it.

    python3 tools/icon.py                         native/res/icon.svg and icon-small.svg -> native/res/icon.ico
    python3 tools/icon.py --svg my.svg            another drawing, for every size
    python3 tools/icon.py --svg my.svg --small-svg my-small.svg
    python3 tools/icon.py --preview sheet.png     also a picture of every size on light and dark
    python3 tools/icon.py --check                 the committed icon.ico is one Windows can use (CI: check.yml)

The .ico is committed: building the game needs none of this. Rendering needs rsvg-convert (librsvg) and Pillow; the
check needs neither. Sizes up to 24 come from the small drawing. 256 is stored as PNG, the others as 32-bit bitmaps,
which every reader of icons understands.
"""
import argparse
import io
import pathlib
import struct
import subprocess
import sys

RES = pathlib.Path(__file__).resolve().parent.parent / "native" / "res"
ICO = RES / "icon.ico"
SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)
SMALL = 24  # the largest size drawn from the small source
PNG = b"\x89PNG\r\n\x1a\n"


def render(svg, size):
    from PIL import Image
    png = subprocess.run(["rsvg-convert", "-a", "-w", str(size), "-h", str(size), str(svg)], check=True, stdout=subprocess.PIPE).stdout
    drawn = Image.open(io.BytesIO(png)).convert("RGBA")
    picture = Image.new("RGBA", (size, size))  # (a drawing that is not square is centred)
    picture.paste(drawn, ((size - drawn.width) // 2, (size - drawn.height) // 2))
    return picture


def bitmap(picture):
    """A bitmap as icons hold it: bottom row first, BGRA, then the 1-bit mask of transparent pixels."""
    size = picture.width
    alpha = picture.getchannel("A").tobytes()
    stride = (size + 31) // 32 * 4
    mask = bytearray()
    for y in reversed(range(size)):
        row = bytearray(stride)
        for x in range(size):
            if alpha[y * size + x] == 0:
                row[x // 8] |= 0x80 >> (x % 8)
        mask += row
    colour = picture.transpose(1).tobytes("raw", "BGRA")  # (1: top to bottom)
    return struct.pack("<IiiHHIIiiII", 40, size, size * 2, 1, 32, 0, len(colour) + len(mask), 0, 0, 0, 0) + colour + mask


def pack(pictures):
    images = []
    for p in pictures:
        if p.width == 256:
            out = io.BytesIO()
            p.save(out, "PNG", optimize=True)
            images.append(out.getvalue())
        else:
            images.append(bitmap(p))
    at = 6 + 16 * len(images)
    head = struct.pack("<HHH", 0, 1, len(images))
    for p, image in zip(pictures, images):
        head += struct.pack("<BBBBHHII", p.width % 256, p.width % 256, 0, 0, 1, 32, len(image), at)
        at += len(image)
    return head + b"".join(images)


def check(data):
    """What is wrong with an .ico (empty: nothing)."""
    try:
        reserved, kind, count = struct.unpack_from("<HHH", data)
        if (reserved, kind) != (0, 1):
            return ["not an .ico file"]
        bad, sizes = [], []
        for i in range(count):
            w, h, _, _, _, bits, length, at = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
            size, image = w or 256, data[at:at + length]
            sizes.append(size)
            if w != h or bits != 32 or len(image) != length:
                bad.append(f"{size}: not a whole square 32-bit image")
            elif size == 256:
                if image[:8] != PNG or struct.unpack_from(">II", image, 16) != (256, 256):
                    bad.append("256: not a 256x256 PNG")
            else:
                want = 40 + size * size * 4 + (size + 31) // 32 * 4 * size
                if length != want or struct.unpack_from("<IiiHHI", image) != (40, size, size * 2, 1, 32, 0):
                    bad.append(f"{size}: not a 32-bit bitmap of that size")
        if tuple(sizes) != SIZES:
            bad.append(f"sizes {sizes}, expected {list(SIZES)}")
        return bad
    except struct.error:
        return ["cut short"]


def preview(pictures, path):
    from PIL import Image
    gap, zoom = 16, 6
    width = gap + sum(p.width + gap for p in pictures)
    enlarged = [p.resize((p.width * zoom, p.height * zoom), 0) for p in pictures if p.width <= 32]
    width = max(width, gap + sum(p.width + gap for p in enlarged))
    band = 256 + 2 * gap + 32 * zoom + gap
    sheet = Image.new("RGB", (width, band * 2))
    for n, back in enumerate(("#f3f3f3", "#202020")):  # Windows 11's light and dark taskbar
        sheet.paste(Image.new("RGB", (width, band), back), (0, n * band))
        for y, row in ((n * band + gap, pictures), (n * band + 256 + 2 * gap, enlarged)):
            x = gap
            for p in row:
                sheet.paste(p, (x, y), p)
                x += p.width + gap
    sheet.save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--svg", type=pathlib.Path, help="the drawing (default: native/res/icon.svg)")
    ap.add_argument("--small-svg", type=pathlib.Path, help=f"the drawing for sizes up to {SMALL} (default: --svg's, or native/res/icon-small.svg)")
    ap.add_argument("--out", type=pathlib.Path, default=ICO)
    ap.add_argument("--preview", type=pathlib.Path, metavar="PNG")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    if not a.check:
        small = a.small_svg or a.svg or RES / "icon-small.svg"
        pictures = [render(small if s <= SMALL else a.svg or RES / "icon.svg", s) for s in SIZES]
        a.out.write_bytes(pack(pictures))
        if a.preview:
            preview(pictures, a.preview)
    bad = check(a.out.read_bytes())
    for line in bad:
        print(f"{a.out}: {line}", file=sys.stderr)
    if not bad:
        print(f"{a.out}: {len(SIZES)} sizes, {a.out.stat().st_size} bytes")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
