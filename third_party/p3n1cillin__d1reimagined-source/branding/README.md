# Branding

Project Tiger's logo is its emblem, a tiger-striped shell with a tiger's head: a community member's design, chosen by the
project's owner; not affiliated with the game's makers.

- `emblem-1024.png`: the master (1024 x 1024, transparent). Every other logo file is scaled down from it.
- `mark-512.png`: 512 x 512. The emulator's Discord presence links to this file by URL, so the name stays. The launcher
  embeds it too (`tools/launcher/src/destiny.rc`, drawn with `drawMark`), and the web UI and the Linux and macOS
  launchers show it.
- `logo-256.png` (the root README), `logo.ico` (16, 24, 32, 48, 64, 256: `Destiny.exe`'s icon).
- `../tools/item_manager/mark.png` (96 x 96): the item manager's page and favicon.
- `wordmark.svg`, `wordmark.png` (2400 x 600, transparent, 120 px left margin): "PROJECT TIGER" in
  [Space Grotesk](https://github.com/floriankarsten/space-grotesk) Medium, `#F2F0EA` (light text for dark backgrounds).
  The SVG holds the glyphs as outlined paths, not text, so it renders without the font.
- `fonts/SpaceGrotesk[wght].woff2`, `fonts/OFL.txt`: the variable font (wght 300 to 700, Florian Karsten, SIL Open Font
  License 1.1) and its licence.

## Artwork set

Drawn in the emblem's style (navy outlines, faceted plates, tiger stripes, one accent colour a picture); our own designs.

- `status/*.jpg` (512 x 512): the Discord status pictures. By kind: `orbit`, `tower`, `social`, `mission`, `strike`, `raid`,
  `crucible`, `arena`, `patrol`; by place: `cosmodrome`, `plaguelands`, `moon`, `venus`, `mars`, `dreadnought`. The game links
  to them by URL, so the names stay.
- `status/badge_*.png` (256 x 256): the small round picture beside it: `solo`, `fireteam`, `native`, `testing`, `host`.
- `node tools/branding/artwork/render.mjs <folder> [name...]` draws all of them again at full size, and the wide pictures
  `banner_discord`, `launcher_background` and `website_header`. Change a picture in `tools/branding/artwork/scenes.mjs`.

## Regenerating

One script writes every logo file above except the master and the fonts. It needs Pillow and fontTools (with brotli, to read
the `.woff2`):

```sh
python tools/branding/render-mark.py
```

Earlier marks stay in git history.
