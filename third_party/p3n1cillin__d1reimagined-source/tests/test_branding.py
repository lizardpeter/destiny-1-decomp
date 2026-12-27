# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/branding/render-mark.py scales the emblem into the logo files and the committed files match it."""
import importlib.util
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FONT = ROOT / "branding" / "fonts" / "SpaceGrotesk[wght].woff2"
try:
    from PIL import Image
    import fontTools  # noqa: F401
    import brotli  # noqa: F401
except ImportError:  # optional: Pillow, fontTools and brotli
    Image = None


def load_script():
    spec = importlib.util.spec_from_file_location("render_mark", ROOT / "tools" / "branding" / "render-mark.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


@unittest.skipUnless(Image, "Pillow, fontTools or brotli is not installed")
class RenderLogo(unittest.TestCase):
    def test_the_artwork_set_has_every_picture_the_discord_status_can_name(self) -> None:
        kinds = "orbit tower social mission strike raid crucible arena patrol"
        places = "cosmodrome plaguelands moon venus mars dreadnought"
        badges = "solo fireteam native testing host"
        status = ROOT / "branding" / "status"
        want = {f"{n}.jpg" for n in f"{kinds} {places}".split()} | {f"badge_{n}.png" for n in badges.split()}
        self.assertEqual({p.name for p in status.iterdir()}, want)
        for name in want:
            with Image.open(status / name) as im:
                self.assertEqual(im.size, (512, 512) if name.endswith(".jpg") else (256, 256), name)

    def test_the_font_and_its_licence_are_in_the_tree(self):
        self.assertTrue(FONT.is_file())
        self.assertIn("SIL OPEN FONT LICENSE", (ROOT / "branding" / "fonts" / "OFL.txt").read_text(encoding="utf-8").upper())

    def test_renders_match_the_committed_files_pixel_for_pixel_within_a_tolerance(self):
        # Decoded pixels, not file bytes: another Pillow or zlib may write different PNG bytes for the same picture.
        mod = load_script()
        for path, fresh in (("branding/mark-512.png", mod.render(512)), ("branding/logo-256.png", mod.render(256)),
                            ("tools/item_manager/mark.png", mod.render(96)), ("branding/wordmark.png", mod.render_wordmark())):
            with Image.open(ROOT / path) as committed:
                self.assertEqual(committed.size, fresh.size, path)
                a, b = fresh.convert("RGBA").tobytes(), committed.convert("RGBA").tobytes()
            worst = max(abs(x - y) for x, y in zip(a, b))
            self.assertLessEqual(worst, 3, f"{path}: largest channel difference {worst}")

    def test_the_mark_has_transparent_corners_and_the_icon_sizes(self):
        with Image.open(ROOT / "branding" / "mark-512.png") as im:
            self.assertEqual(im.size, (512, 512))
            rgba = im.convert("RGBA")
        for xy in ((0, 0), (511, 0), (0, 511), (511, 511)):
            self.assertEqual(rgba.getpixel(xy)[3], 0, xy)
        with Image.open(ROOT / "branding" / "logo.ico") as ico:
            self.assertEqual(sorted(ico.info["sizes"]), [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (256, 256)])

    def test_the_wordmark_png_layout(self):
        with Image.open(ROOT / "branding" / "wordmark.png") as im:
            self.assertEqual(im.size, (2400, 600))
            box = im.convert("RGBA").getchannel("A").getbbox()
        self.assertLessEqual(abs(box[0] - 120), 1)
        self.assertLessEqual(abs((box[1] + box[3]) / 2 - 300), 2)

    def test_the_wordmark_svg_is_the_scripts_output_with_outlined_glyphs(self):
        svg = (ROOT / "branding" / "wordmark.svg").read_text(encoding="utf-8")
        self.assertEqual(svg, load_script().wordmark_svg())
        self.assertNotIn("<text", svg)
        self.assertNotIn("href", svg)
        for number in re.findall(r"-?\d+\.\d+", svg):
            self.assertLessEqual(len(number.split(".")[1]), 2, number)


if __name__ == "__main__":
    unittest.main()
