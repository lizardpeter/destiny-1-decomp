# SPDX-License-Identifier: GPL-2.0-or-later
"""The identifier each usable object and each loot row of a world has in content, for the script runner's `interaction` and
`loot`: the client names what a player used by it (incident 3569, body bit 303) or picked up (incident 3642, which 0x3f6970
says with the row's +0x33C), and it is not the hash of the row's name.
   objectids.py ORACLE PKGDIR EBOOT EXPORT_DIR WORLD [WORLD ...]   -> EXPORT_DIR/WORLD.ids.json {identifier: [[bundle, row index], ...]}, a loot row's with
   a third number, its kind, 35
Chain (56578, by inspection): the bundle tag lists one 88-byte wrapper tag per content row (class at +0x20, target tag at
+0x0C); the class-0x8080092E wrappers are the object rows. The target names its own row, bundle at +0x458, type at +0x45C and
index at +0x45E, and has the identifier at +0x468 (none: the empty name's hash). Loot rows: class 0x808026C1, the same at
+0x300, +0x304, +0x306 and +0x33C. Objects of one kind can share one. A
bundle has one tag for the area where it is there in full and another, an outline without the objects, for the rest of the
world (a patrol's terminals): all its tags are read.
GAME DATA: write OUTSIDE any repository."""
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bundlexport import Oracle  # noqa: E402

OBJECT, LOOT, NONE = 4, 35, (0, 0xFFFFFFFF, 0x811C9DC5)
ROWS = {0x8080092E: (OBJECT, 0x458, 0x468), 0x808026C1: (LOOT, 0x300, 0x33C)}     # class: kind, where its own row is, where its identifier


def identifier(cls, d):
    """(bundle, row kind, row index, identifier) of an object row's or a loot row's definition, or None."""
    kind, at, has = ROWS[cls]
    if len(d) < has + 4 or d[at + 4] != kind:
        return None
    bundle, index, ident = struct.unpack_from('<I', d, at)[0], struct.unpack_from('<h', d, at + 6)[0], struct.unpack_from('<I', d, has)[0]
    return None if ident in NONE else (bundle, kind, index, ident)


def main():
    exe, pkg, eboot, exd, *worlds = sys.argv[1:]
    orc = Oracle(exe, pkg, eboot, os.path.join(exd, '_tags'))
    for world in worlds:
        out, n = {}, 0
        for b in json.load(open(os.path.join(exd, world + '.json'), encoding='utf-8'))['bundles']:
            objects = {(r['typeId'], r['typeIndex']) for r in b['rows'] if r['typeId'] in (OBJECT, LOOT)}
            own = b['tags'] if objects else []
            for t in dict.fromkeys(v for d in map(orc.tag, own) if d for v in struct.unpack_from(f'<{len(d) // 4}I', d)):
                if t >> 24 not in (0x80, 0x81) or t >> 16 == 0x8080 or t == 0x811C9DC5 or t in own:
                    continue
                w = orc.tag(t)
                cls = struct.unpack_from('<I', w, 0x20)[0] if w and len(w) == 88 else None
                if cls not in ROWS:
                    continue
                got = identifier(cls, orc.tag(struct.unpack_from('<I', w, 0x0C)[0]) or b'')
                if got and got[0] == b['bundle'] and got[1:3] in objects:
                    row, rows = [got[0], got[2]] + ([LOOT] if got[1] == LOOT else []), out.setdefault(f'{got[3]:#010x}', [])
                    if row not in rows:
                        rows.append(row)
                        n += 1
        with open(os.path.join(exd, world + '.ids.json'), 'w', encoding='utf-8') as f:
            json.dump(out, f, indent=1, sort_keys=True)
        print(f'{world}: {n} usable objects and loot rows, {len(out)} identifiers', flush=True)


if __name__ == '__main__':
    main()
