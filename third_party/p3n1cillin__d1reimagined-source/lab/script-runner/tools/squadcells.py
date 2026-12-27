# SPDX-License-Identifier: GPL-2.0-or-later
"""Each squad row's CELL COUNT from content, per world, for the script runner's placements.
   squadcells.py ORACLE PKGDIR EBOOT EXPORT_DIR WORLD [WORLD ...]   -> EXPORT_DIR/WORLD.squads.json {row name: cells, bundle:row name: cells}
Chain (56578, by inspection): the bundle tag lists one 88-byte wrapper tag per content row (class at +0x20, target
tag at +0x0C); the class-0x808007BC wrappers are the squad rows, in row order. The target names the squad's definition
at +0x540, whose u64 at +0x20 is the number of cells. Bodies per cell are NOT in the squad's content (identical member entries for [3] and [1, 1]): not exported.
GAME DATA: write OUTSIDE any repository."""
import json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bundlexport import Oracle, rows_of
exe, pkg, eboot, exd = sys.argv[1:5]
o = Oracle(exe, pkg, eboot, os.path.join(exd, '_tags'))
def refs(d, me):
    return [v for v in (struct.unpack_from('<I', d, i)[0] for i in range(0, len(d) - 3, 4)) if v >> 24 in (0x80, 0x81) and v >> 16 != 0x8080 and v != 0x811C9DC5 and v != me]
for world in sys.argv[5:]:
    ex = json.load(open(os.path.join(exd, world + '.json'), encoding='utf-8'))
    out, problems = {}, []
    for b in ex['bundles']:
        sq = [r for r in sorted(b['rows'], key=lambda r: r['typeIndex']) if r['typeId'] == 1]
        if not sq:
            continue
        d = o.tag(b['tag'])
        wraps = []
        for t in dict.fromkeys(refs(d, b['tag'])):
            w = o.tag(t)
            if w and len(w) == 88 and struct.unpack_from('<I', w, 0x20)[0] == 0x808007BC:
                wraps.append(struct.unpack_from('<I', w, 0x0C)[0])
        if len(wraps) != len(sq):
            problems.append(f'{b["bundle"]:#x}: {len(sq)} squad rows, {len(wraps)} squad wrappers: skipped'); continue
        for r, dt in zip(sq, wraps):
            dd = o.tag(dt)
            # The row's host names its definition at +0x540 (tools/squadmap.py); else the first other tag it names that reads.
            at = [struct.unpack_from('<I', dd, 0x540)[0]] if dd and len(dd) >= 0x544 else []
            ro = [t for t in dict.fromkeys(at + (refs(dd, dt) if dd else [])) if t >> 24 in (0x80, 0x81) and t not in (b['tag'], 0x811C9DC5)]
            cells = next((n for n in (struct.unpack_from('<Q', x, 0x20)[0] for x in map(o.tag, ro) if x and len(x) >= 0x28) if 0 < n <= 64), None)
            if cells is None:
                problems.append(f'{r["name"]}: no roster'); continue
            # by bundle too: two areas of one world can use the same name
            out[r['name']] = out[f'{b["bundle"]:#010x}:{r["name"]}'] = cells
    p = os.path.join(exd, world + '.squads.json')
    json.dump(out, open(p, 'w', encoding='utf-8'), indent=1, sort_keys=True)
    print(f'{world}: {sum(":" in k for k in out)} squads -> {p}; problems: {problems[:5]}{" ..." if len(problems) > 5 else ""}')
