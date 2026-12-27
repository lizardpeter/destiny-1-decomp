# Third-party notices

Who made what this project uses, with links, is in [CREDITS.md](CREDITS.md).

Original Project Tiger source and project-authored changes are separate from the external software and game inputs they may interact with. Existing file-level licence notices remain authoritative.

The `patches/rpcs3-*.patch` files contain scoped modifications and upstream source context from RPCS3. RPCS3 retains its contributors' copyright and GPL version 2 licence: https://github.com/RPCS3/rpcs3/blob/master/LICENSE. Preserve that licence and upstream notices in the resulting modified source. These increments require the appropriate external source baseline; they are not a bundled emulator or complete stock installation recipe.

The PS4 helpers retain their GPL-2.0-or-later file annotations. The `ps4/` subtree
now includes aknumbers' Destiny 1 Preservation Project's original source, with its
existing GPL-2.0-or-later notices and `ps4/d1-server/ATTRIBUTION.md`. Its vendored
shadNet schema and client constants retain their upstream attribution. The
root GPL-2.0-only default does not replace these file/subtree notices.
shadPS4 itself and the separately installed LibOrbisPkg and ps4_unfself tools
are not bundled. A modified external LGPL reader must retain its upstream
license and corresponding modified source if redistributed; no such executable
is distributed here. Public-only synthetic fixtures and opt-in native golden
tests are documented in `ps4/README.md`.

`d1-responder`'s chat builds in the `rustrict` crate (MIT OR Apache-2.0, Finn Bear and contributors) and the word
lists of the List of Dirty, Naughty, Obscene, and Otherwise Bad Words by Shutterstock, Inc. and contributors (CC BY 4.0,
`ps4/fixtures/chat/words/`). Details and links: [THIRD_PARTY.md](THIRD_PARTY.md).

Python dependencies are obtained separately through requirements.txt and retain their own licences. The data/ directory holds schemas, logs and update diffs derived from the PS3 research snapshot. Extracted executables, package assets and the oo2core_3_win64.dll binary were removed from the repository and its history on 26 October 2026; supply your own authorised copies. Derived data keeps its original ownership and is not relicensed by the project source licence. Firmware, private keys and account databases are not included. Destiny and related names and content belong to their respective rights holders. The source licence grants no rights to those materials.

Project-authored patch modifications are published as scoped changes on 12 October 2026. Their upstream context remains attributed to its original contributors; the source publication does not claim upstream authorship.

The website's line icons (`website/scripts/build.mjs`) are from [Lucide](https://lucide.dev) (ISC, Lucide Icons and
Contributors; the icons derived from Feather are MIT, Copyright (c) 2013-present Cole Bemis). Full notices:
[website/ASSET_LICENSES.md](website/ASSET_LICENSES.md).

`Destiny.exe` (tools/launcher) embeds and links third-party code and fonts, each unmodified and with its licence in
`tools/launcher/third_party/`: Dear ImGui 1.93.1 (MIT, Copyright (c) 2014-2026 Omar Cornut), Inter 4.1 (SIL OFL 1.1,
Copyright (c) 2016 The Inter Project Authors) and Space Grotesk 2.0.0 (SIL OFL 1.1, Copyright 2020 The Space Grotesk
Project Authors). Their licence texts are shipped in the release's repository snapshot next to the sources. Details
and archive checksums: [THIRD_PARTY.md](THIRD_PARTY.md).

Release zips carry the mission sandbox's runtime (`tools/release/pack_sandbox.py`): the official Node.js program in
`bin/node/` (or `bin/linux/node/`, `bin/macos/node/`), whose own `LICENSE` file is beside it; and in
`third-party/Blam-Network_tiger/` the built poodle, gibbon and BullShcript packages of
https://github.com/Blam-Network/tiger (commit 82c57cb482767e0ba07030e988b7bfaa6b1a4bd9) with
`@craftycodie/cstruct` 2.0.0-alpha.5. Each of these four declares the MIT licence in its `package.json`, names no
copyright holder there and ships no licence file; the MIT terms are these:

```
MIT License

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```
