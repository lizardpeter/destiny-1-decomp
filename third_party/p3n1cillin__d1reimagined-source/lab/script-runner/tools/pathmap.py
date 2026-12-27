# SPDX-License-Identifier: GPL-2.0-or-later
"""Every control path of a world (row type 56) with its points and marker times, read
from YOUR packages, for the runner's command scripts (natives.CommandScript.follow_path: move_to every marker).

   pathmap.py ORACLE PKGDIR EBOOT EXPORT_DIR WORLD [WORLD ...]      (the Oracle reads tags it has not cached yet)
   pathmap.py --cache EXPORT_DIR WORLD [WORLD ...]                  (cached tags only: EXPORT_DIR/_tags/<tag>.bin)
       reads EXPORT_DIR/WORLD.json (bundlexport.py), writes EXPORT_DIR/WORLD.paths.json
   GAME DATA (positions): write OUTSIDE any repository.

What content holds (56578, read from Devil's Lair's dropship_entry_path / dropship_exit_path, tags 0x80CB93D0 /
0x80CB93D1, and the ship room's cp_dropship_fallen01_* ):
 - The bundle tag lists one 88-byte wrapper per row host (class at +0x20, target tag at +0x0C); a control path's
   wrapper class is 0x80800869, one per type-56 row, in row order (as tools/squadmap.py pairs squads).
 - The path's host tag holds its sensor head: u32 bundle, u8 56, u8 0, u16 row index. From there: +0x30 f32 the
   duration; +0x38/+0x40 count / offset of the points (16 bytes: x y z w); +0x48 f32 the duration again; +0x50/+0x58 a
   second array of as many 16-byte records; +0x60/+0x68 count / offset of the marker times (f32, s). An array's offset
   is relative to its own field (squadmap.arr). The client: a move/snap order names a marker index (0x167540 reads its
   time, 0x167750 the position at that time)."""
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from squadmap import arr, u32  # noqa: E402  (the one reader of these arrays)

PATH_WRAP = 0x80800869


class CacheOracle:
    """Cached tags only (EXPORT_DIR/_tags/<tag>.bin): None for a tag not cached."""

    def __init__(self, tags_dir):
        self.dir = tags_dir

    def tag(self, t):
        p = os.path.join(self.dir, f'{t:08x}.bin')
        return open(p, 'rb').read() if os.path.isfile(p) else None


def path_def(d, bundle, index):
    head = d.find(struct.pack('<IBBh', bundle, 56, 0, index))
    if head < 0:
        return None
    f32 = lambda o: struct.unpack_from('<f', d, head + o)[0]
    pn, pp = arr(d, head + 0x38)
    mn, mp = arr(d, head + 0x60)
    if not pp or not mp or pn > 4096 or mn > 256:
        return None
    pts = [[round(v, 3) for v in struct.unpack_from('<3f', d, pp + 16 * j)] for j in range(pn)]
    return {'duration': round(f32(0x30), 4), 'points': pts,
            'markers': [round(struct.unpack_from('<f', d, mp + 4 * j)[0], 4) for j in range(mn)]}


def world_paths(o, ex):
    out = {}
    for b in ex['bundles']:
        rows = sorted((r for r in b['rows'] if r['typeId'] == 56), key=lambda r: r['typeIndex'])
        if not rows:
            continue
        d = o.tag(b['tag'])
        if not d:
            continue
        refs = list(dict.fromkeys(v for v in (u32(d, i) for i in range(0, len(d) - 3, 4))
                                  if v >> 24 in (0x80, 0x81) and v >> 16 != 0x8080 and v != 0x811C9DC5 and v != b['tag']))
        hosts = []
        for t in refs:
            w = o.tag(t)
            if w and len(w) == 88 and u32(w, 0x20) == PATH_WRAP:
                hosts.append(u32(w, 0x0C))
        got = {}
        for r, t in zip(rows, hosts):
            h = o.tag(t)
            p = path_def(h, b['bundle'], r['typeIndex']) if h else None
            if p is None:
                # the pairing is by order; a host that does not carry this row's head is not this row's
                p = next((q for q in (path_def(o.tag(x) or b'', b['bundle'], r['typeIndex']) for x in hosts) if q), None)
            if p:
                got[str(r['typeIndex'])] = {'name': r['name'], **p}
        if got:
            out[str(b['bundle'])] = got
    return out


if __name__ == '__main__':
    if sys.argv[1] == '--cache':
        exd, worlds = sys.argv[2], sys.argv[3:]
        o = CacheOracle(os.path.join(exd, '_tags'))
    else:
        from bundlexport import Oracle
        exe, pkg, eboot, exd = sys.argv[1:5]
        worlds = sys.argv[5:]
        o = Oracle(exe, pkg, eboot, os.path.join(exd, '_tags'))
    for world in worlds:
        ex = json.load(open(os.path.join(exd, world + '.json'), encoding='utf-8'))
        m = world_paths(o, ex)
        json.dump({'world': world, 'generator': 'lab/script-runner tools/pathmap.py', 'bundles': m},
                  open(os.path.join(exd, world + '.paths.json'), 'w', encoding='utf-8'), indent=1)
        n = sum(len(v) for v in m.values())
        print(f'{world}: {n} control paths in {len(m)} bundles')
        for bk, v in m.items():
            for ix, p in v.items():
                print(f"  {int(bk):#010x}/{ix} {p['name']}: {len(p['points'])} points, {p['duration']} s, markers {p['markers']}")
