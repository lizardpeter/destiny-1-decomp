# SPDX-License-Identifier: GPL-2.0-or-later
"""Trigger-volume boxes of a world from its content tags, keyed by the script row names, for
lab teleports and bot routes. GAME DATA: write OUTSIDE any repository.

   volumes.py EXPORT_DIR WORLD          reads EXPORT_DIR/WORLD.json and EXPORT_DIR/_tags/*.bin (tools/tagdump.py fills
                                        them: the tags right after each bundle's own tag), writes EXPORT_DIR/WORLD.volumes.json

Format found by inspection of 56578 tags (cosmo_portal_1): a trigger-volume record carries the bundle hash
(u32), then u16 type id 58 and u16 row index; its box follows at +0xA4: min xyz, pad, max xyz, pad, ... base point at
+0x104 (= +0xA4 + 0x60). The same marker also appears in other lists (no box at +0xA4 there), so a record is taken
only where min < max on every axis. Verified on one world only: check a new world's output before relying on it."""
import json, os, struct, sys


def volumes(export_dir, world):
    ex = json.load(open(os.path.join(export_dir, world + '.json'), encoding='utf-8'))
    names = {(b['bundle'], r['typeId'], r['typeIndex']): r['name'] for b in ex['bundles'] for r in b['rows']}
    bundles = {b['bundle'] for b in ex['bundles']}
    tags = os.path.join(export_dir, '_tags')
    out = {}
    for f in sorted(os.listdir(tags)):
        d = open(os.path.join(tags, f), 'rb').read()
        for bh in bundles:
            pat = struct.pack('<I', bh)
            i = d.find(pat)
            while i >= 0:
                if i + 0x110 <= len(d):
                    ty, ix = struct.unpack_from('<HH', d, i + 4)
                    if ty == 58:
                        mn = struct.unpack_from('<3f', d, i + 0xA4)
                        mx = struct.unpack_from('<3f', d, i + 0xB4)
                        base = struct.unpack_from('<3f', d, i + 0x104)
                        if all(a < b for a, b in zip(mn, mx)) and all(abs(v) < 1e5 for v in mn + mx):
                            name = names.get((bh, 58, ix), f'{bh:#x}/58/{ix}')
                            out[name] = {'bundle': bh, 'typeIndex': ix, 'min': [round(v, 2) for v in mn],
                                         'max': [round(v, 2) for v in mx], 'base': [round(v, 2) for v in base],
                                         'center': [round((a + b) / 2, 2) for a, b in zip(mn, mx)], 'tag': f[:8]}
                i = d.find(pat, i + 4)
    return out


if __name__ == '__main__':
    exd, world = sys.argv[1], sys.argv[2]
    v = volumes(exd, world)
    p = os.path.join(exd, world + '.volumes.json')
    json.dump(v, open(p, 'w', encoding='utf-8'), indent=1, sort_keys=True)
    for k in sorted(v):
        print(f"{k:48} center {v[k]['center']}")
    print(f'{len(v)} volumes -> {p}')
