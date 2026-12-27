# SPDX-License-Identifier: GPL-2.0-or-later
"""Render the Project Tiger logo files and wordmark.

Usage:  python tools/branding/render-mark.py [--out-dir branding] [--item-manager-dir tools/item_manager]

The logo is the emblem in branding/emblem-1024.png (the master: 1024 x 1024, transparent), scaled down with Lanczos into
mark-512.png, logo-256.png, logo.ico (16, 24, 32, 48, 64, 256) and the item manager's mark.png (96). The wordmark is
"PROJECT TIGER" in Space Grotesk Medium (SIL OFL 1.1, branding/fonts/): wordmark.svg holds the glyphs as outlined paths
(no <text>), wordmark.png is its render. branding/mark-512.png keeps its name because the emulator's Discord presence links
to it by URL. Needs fontTools (with brotli, for the .woff2) and Pillow.
"""
import argparse
from pathlib import Path

from fontTools.pens.basePen import BasePen
from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont
from PIL import Image, ImageChops, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
FONT = ROOT / 'branding' / 'fonts' / 'SpaceGrotesk[wght].woff2'

EMBLEM = ROOT / 'branding' / 'emblem-1024.png'
FG = (0xF2, 0xF0, 0xEA)                  # the wordmark's colour
WORD_TEXT, WORD_WGHT = 'PROJECT TIGER', 500
WORD_W, WORD_H, WORD_MARGIN, WORD_SIZE = 2400, 600, 120, 220
ICO_SIZES = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (256, 256)]


def num(v):
    """A number rounded to 2 decimals, without trailing zeros: stable bytes."""
    s = f'{v:.2f}'.rstrip('0').rstrip('.')
    return '0' if s in ('-0', '') else s


class Flatten(BasePen):
    """Collects each contour as a polyline (curves split into straight pieces)."""

    def __init__(self, glyph_set, steps=12):
        super().__init__(glyph_set)
        self.contours, self.steps, self._cur = [], steps, None

    def _moveTo(self, p):
        self._cur = [p]

    def _lineTo(self, p):
        self._cur.append(p)

    def _curveToOne(self, p1, p2, p3):
        p0, n = self._getCurrentPoint(), self.steps
        for i in range(1, n + 1):
            t = i / n
            u = 1 - t
            self._cur.append((u**3 * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t**3 * p3[0],
                              u**3 * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t**3 * p3[1]))

    def _qCurveToOne(self, p1, p2):
        p0, n = self._getCurrentPoint(), self.steps
        for i in range(1, n + 1):
            t = i / n
            u = 1 - t
            self._cur.append((u * u * p0[0] + 2 * u * t * p1[0] + t * t * p2[0], u * u * p0[1] + 2 * u * t * p1[1] + t * t * p2[1]))

    def _closePath(self):
        if self._cur and len(self._cur) > 2:
            self.contours.append(self._cur)
        self._cur = None

    _endPath = _closePath


class Face:
    """Space Grotesk at one weight: glyph outlines laid out left to right (no kerning), in font units."""

    def __init__(self, wght):
        font = TTFont(str(FONT))
        font.flavor = None
        self.font = instantiateVariableFont(font, {'wght': wght})
        self.upm = self.font['head'].unitsPerEm
        self.cmap = self.font.getBestCmap()
        self.glyphs = self.font.getGlyphSet()
        self.hmtx = self.font['hmtx']

    def layout(self, text):
        """[(glyph name, x offset in font units)] and the ink box (xmin, ymin, xmax, ymax), y up."""
        x, items, box = 0, [], None
        for ch in text:
            name = self.cmap[ord(ch)]
            items.append((name, x))
            bp = BoundsPen(self.glyphs)
            self.glyphs[name].draw(bp)
            if bp.bounds:
                b = (bp.bounds[0] + x, bp.bounds[1], bp.bounds[2] + x, bp.bounds[3])
                box = b if box is None else (min(box[0], b[0]), min(box[1], b[1]), max(box[2], b[2]), max(box[3], b[3]))
            x += self.hmtx[name][0]
        return items, box

    def draw(self, items, pen, scale, ox, oy):
        """Draws the glyphs into `pen`; (ox, oy) is the output position of font unit (0, 0), y flipped to down."""
        for name, x in items:
            self.glyphs[name].draw(TransformPen(pen, (scale, 0, 0, -scale, ox + x * scale, oy)))

    def svg_path(self, items, scale, ox, oy):
        pen = SVGPathPen(self.glyphs, ntos=num)
        self.draw(items, pen, scale, ox, oy)
        return pen.getCommands()

    def mask(self, items, scale, ox, oy, size, factor):
        """An 'L' mask `size` pixels square (or a (w, h) pair), `factor` times the output scale, of the glyphs (non-zero fill)."""
        w, h = size if isinstance(size, tuple) else (size, size)
        pen = Flatten(self.glyphs)
        self.draw(items, pen, scale * factor, ox * factor, oy * factor)
        outer, holes = Image.new('L', (w * factor, h * factor), 0), Image.new('L', (w * factor, h * factor), 0)
        for c in pen.contours:
            area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(c, c[1:] + c[:1]))
            # TrueType outers run clockwise (y up); after the y flip that is a positive area here, and a hole is negative
            ImageDraw.Draw(outer if area > 0 else holes).polygon(c, fill=255)
        return ImageChops.subtract(outer, holes)


def render(size):
    """The emblem as a size x size RGBA image."""
    with Image.open(EMBLEM) as im:
        return im.convert('RGBA').resize((size, size), Image.LANCZOS)


def wordmark_layout():
    face = Face(WORD_WGHT)
    items, box = face.layout(WORD_TEXT)
    scale = WORD_SIZE / face.upm
    ox = WORD_MARGIN - box[0] * scale
    oy = WORD_H / 2 + (box[1] + box[3]) / 2 * scale               # the ink box is centred vertically
    return face, items, scale, ox, oy


def render_wordmark():
    face, items, scale, ox, oy = wordmark_layout()
    f = 4
    img = Image.new('RGBA', (WORD_W * f, WORD_H * f), FG + (0,))
    img.paste(Image.new('RGBA', img.size, FG + (255,)), (0, 0), face.mask(items, scale, ox, oy, (WORD_W, WORD_H), f))
    return img.resize((WORD_W, WORD_H), Image.BOX)


def wordmark_svg():
    face, items, scale, ox, oy = wordmark_layout()
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d">\n'
            '<title>Project Tiger</title>\n'
            '<path d="%s" fill="%s"/>\n'
            '</svg>\n') % (WORD_W, WORD_H, WORD_W, WORD_H, face.svg_path(items, scale, ox, oy), '#%02X%02X%02X' % FG)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--out-dir', default=str(ROOT / 'branding'))
    ap.add_argument('--item-manager-dir', default=str(ROOT / 'tools' / 'item_manager'))
    args = ap.parse_args()
    out, items = Path(args.out_dir), Path(args.item_manager_dir)
    out.mkdir(parents=True, exist_ok=True)
    items.mkdir(parents=True, exist_ok=True)
    (out / 'wordmark.svg').write_text(wordmark_svg(), encoding='utf-8', newline='\n')
    render(512).save(out / 'mark-512.png', optimize=True)
    render(256).save(out / 'logo-256.png', optimize=True)
    render(256).save(out / 'logo.ico', sizes=ICO_SIZES)
    render(96).save(items / 'mark.png', optimize=True)
    render_wordmark().save(out / 'wordmark.png', optimize=True)
    print(f'wrote wordmark.svg, mark-512.png, logo-256.png, logo.ico, wordmark.png in {out} and mark.png in {items}')


if __name__ == '__main__':
    main()
