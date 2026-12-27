# SPDX-License-Identifier: GPL-2.0-or-later
"""Every AI objective's
task list from content, per world, so the script runner can give a placed squad its orders when the script gave none.
   squadorders.py ORACLE PKGDIR EBOOT EXPORT_DIR WORLD [WORLD ...]   -> EXPORT_DIR/WORLD.orders.json
   {"<bundle>": [{"name": objective row name, "typeIndex": n, "tasks": [{"influencer": k, "name": FNV-1 of the task's name}]}]}
Chain (56578, by inspection, the wrappers of tools/squadcells.py): the bundle tag lists one 88-byte wrapper tag per
content row (class at +0x20, target at +0x0C); class 0x80800560 wrappers are the objective rows, in row order (the
Devils' Lair's blast: 3 wrappers -> obj_tank, obj_ground, obj_shanks, whose task roles name those squads). The objective
definition holds the task list (class 0x8080050B, count 8 bytes before the class word, 0x28-byte records) and the task
name list (class 0x80800070, FNV-1 hashes, entry 0 the empty name). Record +0x0C is the index of the task's name in that
list, and it is the value the squad row carries as the task's influencer (the blast's set_task(i, +0x0C) moved its
squads out in game). Which name a squad answers to is the runner's rule (runtime.py default orders), not content.
GAME DATA: write OUTSIDE any repository."""
import json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bundlexport import Oracle

OBJECTIVE_WRAPPER, TASKS, NAMES = 0x80800560, 0x8080050B, 0x80800070


def refs(d, me):
    return [v for v in (struct.unpack_from('<I', d, i)[0] for i in range(0, len(d) - 3, 4)) if v >> 24 in (0x80, 0x81) and v >> 16 != 0x8080 and v != 0x811C9DC5 and v != me]


def block(d, cls, size):
    """(count, first entry offset) of the block whose class word is `cls`, or None."""
    i = d.find(struct.pack('<I', cls))
    if i < 8:
        return None
    n = struct.unpack_from('<I', d, i - 8)[0]
    if not 0 <= n < 1000 or i + 8 + n * size > len(d):
        return None
    return n, i + 8


def tasks_of(dd):
    t = block(dd, TASKS, 0x28)
    nm = block(dd, NAMES, 4)
    if not t:
        return []
    names = [struct.unpack_from('<I', dd, nm[1] + 4 * k)[0] for k in range(nm[0])] if nm else []
    out = []
    for k in range(t[0]):
        inf = struct.unpack_from('<I', dd, t[1] + k * 0x28 + 0x0C)[0]
        out.append({'influencer': inf, 'name': names[inf] if inf < len(names) else None})
    return out


if __name__ == '__main__':
    exe, pkg, eboot, exd = sys.argv[1:5]
    o = Oracle(exe, pkg, eboot, os.path.join(exd, '_tags'))
    for world in sys.argv[5:]:
        ex = json.load(open(os.path.join(exd, world + '.json'), encoding='utf-8'))
        out, problems, n_obj = {}, [], 0
        for b in ex['bundles']:
            objs = [r for r in sorted(b['rows'], key=lambda r: r['typeIndex']) if r['typeId'] == 3]
            if not objs:
                continue
            d = o.tag(b['tag'])
            if not d:
                problems.append(f'{b["bundle"]:#x}: bundle tag missing'); continue
            defs = []
            for t in dict.fromkeys(refs(d, b['tag'])):
                w = o.tag(t)
                if w and len(w) == 88 and struct.unpack_from('<I', w, 0x20)[0] == OBJECTIVE_WRAPPER:
                    defs.append(struct.unpack_from('<I', w, 0x0C)[0])
            if len(defs) != len(objs):
                problems.append(f'{b["bundle"]:#x}: {len(objs)} objective rows, {len(defs)} objective wrappers: skipped'); continue
            lst = []
            for r, dt in zip(objs, defs):
                dd = o.tag(dt)
                if not dd:
                    problems.append(f'{r.get("name")}: no definition'); continue
                lst.append({'name': r.get('name'), 'typeIndex': r['typeIndex'], 'tasks': tasks_of(dd), 'tag': dt})
                n_obj += 1
            out[str(b['bundle'])] = lst
        p = os.path.join(exd, world + '.orders.json')
        json.dump(out, open(p, 'w', encoding='utf-8'), indent=1, sort_keys=True)
        print(f'{world}: {n_obj} objectives in {len(out)} bundles -> {p}; problems: {problems[:6]}{" ..." if len(problems) > 6 else ""}')
