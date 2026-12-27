# SPDX-License-Identifier: GPL-2.0-or-later
"""Where the nav points of a world stand in content, for the script runner's `nav_point_activate`: the client finds a nav point's place
itself only while the area it belongs to is loaded, and takes the place the host sends until then (56578 0x3d8a62).
   navpoints.py ORACLE PKGDIR EBOOT EXPORT_DIR WORLD [WORLD ...]   -> EXPORT_DIR/WORLD.navs.json {bundle: {row index: [x, y, z]}}
Chain (56578, by inspection): the bundle tag lists 88-byte wrapper tags (objectids.py); the class-0x808008BC one is its table of nav
points. At +0x228 and +0x238 it has two lists (a count, then where the list is, from there), each with a 16-byte head: 24 bytes a
point with its bundle at +8, type at +0xC and index at +0xE; and in the same order 48 bytes with the index at +4 and the place at +0x20.
GAME DATA: write OUTSIDE any repository."""
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bundlexport import Oracle  # noqa: E402

NAV_POINT, TABLE = 44, 0x808008BC


def places(d):
    """{(bundle, row index): [x, y, z]} of a table of nav points; what does not read as one is left out."""
    if len(d) < 0x248:
        return {}
    (n, to_rows), (m, to_places) = (struct.unpack_from('<QQ', d, at) for at in (0x228, 0x238))
    rows, where = 0x230 + to_rows + 16, 0x240 + to_places + 16
    if n != m or rows + 24 * n > len(d) or where + 48 * n > len(d):
        return {}
    out = {}
    for i in range(n):
        bundle, kind, index = struct.unpack_from('<IHh', d, rows + 24 * i + 8)
        if kind == NAV_POINT and struct.unpack_from('<I', d, where + 48 * i + 4)[0] == index:
            out[bundle, index] = [round(v, 3) for v in struct.unpack_from('<3f', d, where + 48 * i + 0x20)]
    return out


def main():
    exe, pkg, eboot, exd, *worlds = sys.argv[1:]
    orc = Oracle(exe, pkg, eboot, os.path.join(exd, '_tags'))
    for world in worlds:
        out = {}
        for b in json.load(open(os.path.join(exd, world + '.json'), encoding='utf-8'))['bundles']:
            own = b['tags'] if any(r['typeId'] == NAV_POINT for r in b['rows']) else []
            for t in dict.fromkeys(v for d in map(orc.tag, own) if d for v in struct.unpack_from(f'<{len(d) // 4}I', d)):
                if t >> 24 not in (0x80, 0x81) or t >> 16 == 0x8080 or t == 0x811C9DC5 or t in own:
                    continue
                w = orc.tag(t)
                if w and len(w) == 88 and struct.unpack_from('<I', w, 0x20)[0] == TABLE:
                    for (bundle, index), place in places(orc.tag(struct.unpack_from('<I', w, 0x0C)[0]) or b'').items():
                        if bundle == b['bundle']:
                            out.setdefault(str(bundle), {})[str(index)] = place
        with open(os.path.join(exd, world + '.navs.json'), 'w', encoding='utf-8') as f:
            json.dump(out, f, indent=1, sort_keys=True)
        print(f'{world}: {sum(map(len, out.values()))} nav points', flush=True)


if __name__ == '__main__':
    main()
