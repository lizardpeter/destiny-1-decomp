# SPDX-License-Identifier: GPL-2.0-or-later
"""Each SEQUENCE row's length from content, per world, for the script runner.
   seqdurations.py ORACLE PKGDIR EBOOT EXPORT_DIR WORLD [WORLD ...]   -> EXPORT_DIR/WORLD.sequences.json
   {"<bundle>:<typeIndex>": {"name": row name, "seconds": f32, "content": content tag}}
Chain (56578, by inspection, same wrappers as tools/squadcells.py): the bundle tag lists one 88-byte wrapper
tag per content row (class at +0x20, target at +0x0C); class 0x808026B9 wrappers are the sequence rows. A sequence
definition holds a 0x808029A1 block: +0x10 the sequence's content tag, +0x14 an f32 that is 0 for music cues and the
alarm and 1.2 to 22.1 s for the Devils' Lair's dialogue rows (read as the line's length: open until a native run shows
a line ending at it). The definition ends with its row name, so rows are matched by NAME, not by order.
GAME DATA: write OUTSIDE any repository."""
import json, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bundlexport import Oracle
exe, pkg, eboot, exd = sys.argv[1:5]
o = Oracle(exe, pkg, eboot, os.path.join(exd, '_tags'))
def refs(d, me):
    return [v for v in (struct.unpack_from('<I', d, i)[0] for i in range(0, len(d) - 3, 4)) if v >> 24 in (0x80, 0x81) and v >> 16 != 0x8080 and v != 0x811C9DC5 and v != me]
for world in sys.argv[5:]:
    ex = json.load(open(os.path.join(exd, world + '.json'), encoding='utf-8'))
    out, problems = {}, []
    for b in ex['bundles']:
        rows = {r['name']: r['typeIndex'] for r in b['rows'] if r['typeId'] == 5}
        if not rows:
            continue
        d = o.tag(b['tag'])
        if not d:
            problems.append(f'{b["bundle"]:#x}: bundle tag missing'); continue
        for t in dict.fromkeys(refs(d, b['tag'])):
            w = o.tag(t)
            if not (w and len(w) == 88 and struct.unpack_from('<I', w, 0x20)[0] == 0x808026B9):
                continue
            dt = struct.unpack_from('<I', w, 0x0C)[0]
            dd = o.tag(dt)
            if not dd:
                problems.append(f'{dt:#x}: no definition'); continue
            names = re.findall(rb'[A-Za-z_0-9\.\[\]]{3,}\x00', dd)
            name = names[-1][:-1].decode() if names else None
            i = dd.find(struct.pack('<I', 0x808029A1))
            if name not in rows or i < 0:
                problems.append(f'{dt:#x}: {name} not matched'); continue
            content, secs = struct.unpack_from('<If', dd, i + 0x10)
            out[f'{b["bundle"]}:{rows[name]}'] = {'name': name, 'seconds': round(secs, 3), 'content': f'{content:#010x}'}
    p = os.path.join(exd, world + '.sequences.json')
    json.dump(out, open(p, 'w', encoding='utf-8'), indent=1, sort_keys=True)
    print(f'{world}: {len(out)} sequences -> {p}; problems: {problems[:6]}{" ..." if len(problems) > 6 else ""}')
    for k, v in sorted(out.items(), key=lambda kv: kv[1]['name']):
        print(f'   {k:16s} {v["name"]:48s} {v["seconds"]:7.3f} {v["content"]}')
