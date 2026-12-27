# SPDX-License-Identifier: GPL-2.0-or-later
"""Where the chests and material nodes of a world's public areas can stand, for the activity host (world_loot.rs): each is one object row
with a list of places, and the host says at which of them it is.
   lootplaces.py ORACLE PKGDIR EBOOT EXPORT_DIR WORLD [WORLD ...]
     -> EXPORT_DIR/WORLD.places.json {bundle: {row index: {"kind": "chest" or "node", "places": [[x, y, z], ...]}}}
Chain (56578, by inspection): the object rows as in objectids.py (wrapper class 0x8080092E; the target names its own row at +0x458). The
target has its places at +0x480: a count, then where the list is, from there; a 16-byte head, then 0x90 bytes a place, which stands at
+0x30. The client takes the one whose number the row carries at +4 (0x124af7).
GAME DATA: write OUTSIDE any repository."""
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bundlexport import Oracle  # noqa: E402

OBJECT, OBJECT_CLASS, SIZE = 4, 0x8080092E, 0x90
# the rows' own names, by what they start with: Spinmetal, Helium, Spirit Bloom, Relic Iron
KINDS = {'chest_': 'chest', 'thorium_': 'node', 'coils_': 'node', 'bloom_': 'node', 'iron_': 'node'}


def kind_of(name):
    return next((kind for start, kind in KINDS.items() if (name or '').startswith(start)), None)


def places(d):
    """(bundle, row index, [[x, y, z], ...]) of an object row's definition, or None when it does not read as one."""
    if len(d) < 0x490 or d[0x45C] != OBJECT:
        return None
    bundle, index = struct.unpack_from('<I', d, 0x458)[0], struct.unpack_from('<h', d, 0x45E)[0]
    n, to = struct.unpack_from('<QQ', d, 0x480)
    at = 0x488 + to + 16
    if at + SIZE * n > len(d):
        return None
    return bundle, index, [[round(v, 3) for v in struct.unpack_from('<3f', d, at + SIZE * i + 0x30)] for i in range(n)]


def main():
    exe, pkg, eboot, exd, *worlds = sys.argv[1:]
    orc = Oracle(exe, pkg, eboot, os.path.join(exd, '_tags'))
    for world in worlds:
        out, n = {}, 0
        for b in json.load(open(os.path.join(exd, world + '.json'), encoding='utf-8'))['bundles']:
            kinds = {r['typeIndex']: kind_of(r.get('name')) for r in b['rows'] if r['typeId'] == OBJECT and kind_of(r.get('name'))}
            own = b['tags'] if kinds else []
            for t in dict.fromkeys(v for d in map(orc.tag, own) if d for v in struct.unpack_from(f'<{len(d) // 4}I', d)):
                if t >> 24 not in (0x80, 0x81) or t >> 16 == 0x8080 or t == 0x811C9DC5 or t in own:
                    continue
                w = orc.tag(t)
                if not w or len(w) != 88 or struct.unpack_from('<I', w, 0x20)[0] != OBJECT_CLASS:
                    continue
                got = places(orc.tag(struct.unpack_from('<I', w, 0x0C)[0]) or b'')
                # one place: a leftover of the makers' (chest_temp), not something that moves about
                if got and got[0] == b['bundle'] and got[1] in kinds and len(got[2]) > 1:
                    out.setdefault(str(got[0]), {})[str(got[1])] = {'kind': kinds[got[1]], 'places': got[2]}
        with open(os.path.join(exd, world + '.places.json'), 'w', encoding='utf-8') as f:
            json.dump(out, f, indent=1, sort_keys=True)
        rows = [r for b in out.values() for r in b.values()]
        print(f'{world}: {len(rows)} chests and material nodes, {sum(len(r["places"]) for r in rows)} places', flush=True)


if __name__ == '__main__':
    main()
