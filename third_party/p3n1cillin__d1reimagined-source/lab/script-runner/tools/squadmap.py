# SPDX-License-Identifier: GPL-2.0-or-later
"""Decode which squad took which orders, for every strike and story: for every squad of a world, the
objective task its own content points at, with the evidence and a confidence, read from YOUR packages.

   squadmap.py ORACLE PKGDIR EBOOT EXPORT_DIR WORLD [WORLD ...]
       reads EXPORT_DIR/WORLD.json (bundlexport.py), writes EXPORT_DIR/WORLD.squadmap.json and WORLD.squadmap.txt
   GAME DATA (row names, positions): write OUTSIDE any repository.

What content holds (56578, by inspection; cosmo_portal_1, act_cosmo_m0_highway, act_cosmo_m0_5_hangar):
 - The bundle tag lists one 88-byte wrapper per row host (class at +0x20, target tag at +0x0C).
 - Class 0x80800548 (one per bundle with AI): the AI areas. Firing areas (row type 41) are class 0x8080148C records,
   0x80 bytes: +0x08 row index, +0x10 min, +0x20 max, +0x30/+0x38 count/offset of the polygon points (16 bytes each),
   +0x50 height. Firing area sets (row type 42) are class 0x80801330 records, 0x20 bytes: +0x08 row index,
   +0x10/+0x18 count/offset of members (8 bytes each: u32 0, u32 the firing area record's ordinal).
 - Class 0x80800560: an objective. Its tasks (class 0x8080050B, 0x28 bytes) carry +0x0C the influencer (the index of
   the task's name in the name list, class 0x80800070) and +0x10/+0x18 count/offset of options (0x24 bytes; +0x1C the
   option's firing area set as a row reference: u32 bundle, u16 type 42, u16 index). Every option of a task names
   one set; the client picks among them (the server gives the task).
 - Class 0x808007BC: a squad. Its host names the squad definition at +0x540; that holds +0x20 the cells,
   +0x30 spawn points (0x30 bytes each, xyz first) and +0x40 spawn areas (0x20 bytes each: xyz, radius).
Nothing in content says which task a squad takes: the server script did (set_task, by name). What content does
carry is the designers' naming and the places: a task named after the squad (left01 for sq_fallen_left01), or its
default ("default_fallen01" for sq_bossbattle_fallen01), and firing areas beside the squad's spawn. Ground truth
(restored scripts) shows the names are NOT always the squad's, so a squad gets a task here only when name and place agree, and the
report says which evidence each answer rests on."""
import json, math, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

AI_AREAS, OBJECTIVE, SQUAD = 0x80800548, 0x80800560, 0x808007BC
TASKS, NAMES, FA_REC, FAS_REC = 0x8080050B, 0x80800070, 0x8080148C, 0x80801330
EMPTY = 0x811C9DC5
NEAR_M = 25.0            # a task's area this close to the squad's spawn agrees with a name (open value of ours)


def fnv1(s):
    h = EMPTY
    for c in s.encode():
        h = (h * 0x01000193) & 0xFFFFFFFF
        h ^= c
    return h


def u32(d, o): return struct.unpack_from('<I', d, o)[0]
def u64(d, o): return struct.unpack_from('<Q', d, o)[0]


def arr(d, off):
    """(count, first element offset) of the array whose count is at `off` (u64) and offset at off+8."""
    n = u64(d, off)
    return (n, off + 8 + u64(d, off + 8) + 0x10) if n else (0, None)


def body(d, cls):
    i = d.find(struct.pack('<I', cls))
    if i < 8:
        return 0, None
    n = u64(d, i - 8)
    return (n, i + 8) if 0 < n < 100000 else (0, None)


def ai_areas(d):
    """{fa row index: {centre, points, height}}, {fas row index: [fa row index]}"""
    n, fb = body(d, FA_REC)
    fas, order = {}, []
    for k in range(n):
        r = fb + k * 0x80
        idx = u64(d, r + 8)
        pn, pd = arr(d, r + 0x30)
        pts = [struct.unpack_from('<3f', d, pd + 16 * j) for j in range(pn)] if pd else []
        if not pts:
            pts = [tuple((a + b) / 2 for a, b in zip(struct.unpack_from('<3f', d, r + 0x10), struct.unpack_from('<3f', d, r + 0x20)))]
        c = tuple(sum(p[i] for p in pts) / len(pts) for i in range(3))
        fas[idx] = {'centre': c, 'height': struct.unpack_from('<f', d, r + 0x50)[0]}
        order.append(idx)
    n, sb = body(d, FAS_REC)
    sets = {}
    for k in range(n):
        r = sb + k * 0x20
        mn, md = arr(d, r + 0x10)
        sets[u64(d, r + 8)] = [order[u32(d, md + 8 * j + 4)] for j in range(mn) if u32(d, md + 8 * j + 4) < len(order)] if md else []
    return fas, sets


def objective(d, bundle):
    """[{k, influencer, name (hash), sets: [fas row index]}] (squadorders.tasks_of's records, with their options)"""
    tn, to = body(d, TASKS)
    nn, no = body(d, NAMES)
    names = [u32(d, no + 4 * j) for j in range(nn)] if no else []
    out = []
    for k in range(tn):
        r = to + k * 0x28
        inf = u32(d, r + 0x0C)
        on, od = arr(d, r + 0x10)
        sets = []
        for j in range(on):
            o = od + j * 0x24
            if u32(d, o + 0x1C) == bundle and struct.unpack_from('<H', d, o + 0x20)[0] == 42:
                sets.append(struct.unpack_from('<H', d, o + 0x22)[0])
        out.append({'k': k, 'influencer': inf, 'name': names[inf] if inf < len(names) else None, 'sets': sets})
    return out


def spawn(d):
    """[xyz] of the squad definition's spawn points and spawn areas"""
    out = []
    n, p = arr(d, 0x30)
    out += [struct.unpack_from('<3f', d, p + 0x30 * j) for j in range(n)] if p else []
    n, p = arr(d, 0x40)
    out += [struct.unpack_from('<3f', d, p + 0x20 * j) for j in range(n)] if p else []
    return [q for q in out if all(abs(v) < 1e5 for v in q)]


def stems(row_name):
    """The squad's own name and its shorter forms, most specific first: sq_ off; then leading words off one at a time;
    each also with trailing digits or a trailing _<letter> off (natives.py's rule). [(text, leading words dropped,
    trailing parts stripped)], sorted by (stripped, dropped)."""
    s = re.sub(r'\[\d+\]$', '', row_name.split('.')[-1])
    s = s[3:] if s.startswith('sq_') else s
    words = s.split('_')
    out, seen = [], set()
    for i in range(len(words)):
        t, strips = '_'.join(words[i:]), 0
        while t and t not in seen:
            seen.add(t)
            out.append((t, i, strips))
            if re.search(r'\d$', t):
                t = re.sub(r'\d+$', '', t)
            elif re.search(r'_[A-Za-z]$', t):
                t = t[:-2]
            elif t.endswith('_'):
                t = t[:-1]
            else:
                break
            strips += 1
    out = [c for c in out if len(re.findall(r'[A-Za-z]', c[0])) >= 3]    # 'b', '2_b', '01' name nothing
    return sorted(out, key=lambda c: (c[2], c[1]))


def transport(row_name, actor_names):
    """A dropship squad (its name, or every named member a pilot or dropship): it carries, it takes no orders."""
    last = row_name.split('.')[-1]
    return 'dropship' in last or (bool(actor_names) and all(n in ('pilot', 'dropship') for n in actor_names))


def dist(a, b): return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))


def decide(sq, tasks_by_obj, fa, sets, names=None):
    """The first (most specific) form of the squad's name that a task carries, as itself or as default_<form>, and how
    far that task's areas are from the squad's spawn."""
    centre = tuple(sum(p[i] for p in sq['spawn']) / len(sq['spawn']) for i in range(3)) if sq['spawn'] else None
    by_hash = {}
    for ob in tasks_by_obj:
        for t in ob['tasks']:
            areas = [fa[m]['centre'] for s_ in t['sets'] for m in sets.get(s_, []) if m in fa]
            dmin = min((dist(centre, a) for a in areas), default=None) if centre else None
            by_hash.setdefault(t['name'], []).append((ob, t, dmin))
    near = sorted((d_, ob['typeIndex'], ob['name'], t['k'], t['influencer'], t['name'])
                  for lst in by_hash.values() for ob, t, d_ in lst if d_ is not None)
    v = {'spawn': [round(x, 1) for x in centre] if centre else None,
         'nearest': [{'objective': o_, 'objective_name': on, 'task': k, 'influencer': i, 'task_hash': f'{h:#010x}' if h else None,
                      'area_m': round(d_, 1)} for d_, o_, on, k, i, h in near[:3]]}
    if sq.get('transport'):
        v['verdict'] = {'confidence': 'none', 'why': 'a transport (dropship): it carries squads, it takes no orders'}
        return v
    # What names the squad: a task named after a form of its name (left01 for sq_fallen_left01) or its default
    # (default_fallen01 for sq_bossbattle_fallen01); a task whose only area is the firing area named after a form of its
    # name (fa_fallen_mid05 is the whole of the blast's 'mid_sniper', where sq_fallen_mid05 spawns). Ranked: a whole form
    # of the name (trailing number kept) before a cut one (anticheese02 -> anticheese); at the same cut, a task named after
    # it before a firing area (the blast's rear01 is task 'rear01', not 'retreat_point' whose only area is fa_fallen_rear01);
    # then fewer leading words off. The best is the verdict; the rest stay as alternatives for contest().
    names = names or {}
    cands, notes = [], []
    for text, dropped, stripped in stems(sq['name']):
        for pre, role in (('', 'its name'), ('default_', 'its default')):
            hits = by_hash.get(fnv1(pre + text), [])
            if len({(ob['typeIndex'], t['k']) for ob, t, _ in hits}) > 1:
                notes.append(f"'{pre + text}' names more than one task")
                continue
            for ob, t, d_ in hits[:1]:
                cands.append(((min(stripped, 1), 0, dropped, stripped), ob, t, d_, pre + text,
                              f"{role}" + (f" ({dropped} leading word(s) off)" if dropped else '') + (f" ({stripped} trailing part(s) off)" if stripped else '')))
        fa_name = 'fa_' + text
        pure = [(ob, t, d_) for lst in by_hash.values() for ob, t, d_ in lst
                if any(sets.get(s_) for s_ in t['sets']) and all(names.get(m) == fa_name for s_ in t['sets'] for m in sets.get(s_, []))]
        tie = False
        if len(pure) > 1:
            same = (len({ob['typeIndex'] for ob, _, _ in pure}) == 1 and
                    len({tuple(sorted(m for s_ in t['sets'] for m in sets.get(s_, []))) for _, t, _ in pure}) == 1)
            if not same:
                notes.append(f"{fa_name} is the whole of several tasks")
                continue
            # one objective, several tasks of exactly this one area (the refinery's trash: tasks 1 and 4 are both
            # fa_trash01_hive02 alone): the place is the same whichever it is; the first is taken (medium at most)
            pure, tie = [min(pure, key=lambda p_: p_[1]['k'])], True
        for ob, t, d_ in pure:
            cands.append(((min(stripped, 1), 1, dropped, stripped), ob, t, d_, f"{t['name']:#010x}" if t['name'] is not None else None,
                          f"its firing area: the task's only area is {fa_name}" + ('; another task of this objective has the same one area: the first is taken' if tie else ''), tie))
    cands.sort(key=lambda c: c[0])
    out = []
    for c in cands:
        rank, ob, t, d_, tname, why = c[:6]
        tie = c[6] if len(c) > 6 else False
        if any((o['objective'], o['task']) == (ob['typeIndex'], t['k']) for o in out):
            continue
        agrees = d_ is not None and (d_ <= NEAR_M or (near and (near[0][1], near[0][3]) == (ob['typeIndex'], t['k'])))
        out.append({'objective': ob['typeIndex'], 'objective_name': ob['name'], 'task': t['k'], 'influencer': t['influencer'],
                    'task_name': tname, 'area_m': None if d_ is None else round(d_, 1),
                    'confidence': 'high' if agrees and not tie else 'medium',
                    'why': why + (f", its area {d_:.0f} m from the spawn" if d_ is not None else ', no area')})
    if out:
        v['verdict'], v['alternatives'] = out[0], out[1:]
        return v
    v['verdict'] = {'confidence': 'none', 'why': 'no task carries its name' + (f" ({'; '.join(notes)})" if notes else '') + (
        f"; nearest area: {near[0][2]} task {near[0][3]} at {near[0][0]:.0f} m (place alone is not evidence)" if near else '')}
    return v


def contest(squads):
    """Squads that reach one task from DIFFERENT names (trash01_hive01, objective_hive01 and playfight_hive01 all give
    'hive01'): only the one spawned nearest the task keeps it; the others take their next answer (trash01_hive01: the
    task whose only area is fa_trash01_hive01) or none. Squads of one name family (anticheese01, anticheese02) may
    share a task, as the designers named it."""
    for _ in range(4):
        claims, changed = {}, False
        for sq in squads:
            vd = sq['verdict']
            if 'task' in vd:
                claims.setdefault((vd['objective'], vd['task']), []).append(sq)
        for key, lst in claims.items():
            fams = {re.sub(r'\d+$|_[A-Za-z]$', '', sq['name'].split('.')[-1]) for sq in lst}
            if len(lst) < 2 or len(fams) < 2:
                continue
            best = min(lst, key=lambda sq: sq['verdict']['area_m'] if sq['verdict']['area_m'] is not None else 1e9)
            for sq in lst:
                if sq is best:
                    continue
                lost = sq['verdict']
                alts = [a for a in sq.get('alternatives', []) if (a['objective'], a['task']) != key]
                if alts:
                    sq['verdict'], sq['alternatives'] = dict(alts[0], why=alts[0]['why'] + f"; ('{lost['task_name']}' went to {best['name']})"), alts[1:]
                else:
                    sq['verdict'] = {'confidence': 'none', 'why': f"'{lost['task_name']}' is contested; {best['name']} spawns nearer its area"}
                changed = True
        if not changed:
            return


def world_map(o, ex):
    out = {}
    for b in ex['bundles']:
        rows = sorted(b['rows'], key=lambda r: r['typeIndex'])
        squads = [r for r in rows if r['typeId'] == 1]
        objs = [r for r in rows if r['typeId'] == 3]
        if not squads or not objs:
            continue
        d = o.tag(b['tag'])
        if not d:
            continue
        refs = [u32(d, i) for i in range(0, len(d) - 3, 4)]
        refs = list(dict.fromkeys(v for v in refs if v >> 24 in (0x80, 0x81) and v >> 16 != 0x8080 and v != b['tag']))
        wrap = {}
        for t in refs:
            w = o.tag(t)
            if w and len(w) == 88:
                wrap.setdefault(u32(w, 0x20), []).append(u32(w, 0x0C))
        fa, sets = ({}, {})
        if wrap.get(AI_AREAS):
            ad = o.tag(wrap[AI_AREAS][0])
            if ad:
                fa, sets = ai_areas(ad)
        names = {r['typeIndex']: r['name'] for r in rows}
        tasks_by_obj = []
        for r, t in zip(objs, wrap.get(OBJECTIVE, [])):
            dd = o.tag(t)
            if dd:
                tasks_by_obj.append({'typeIndex': r['typeIndex'], 'name': r['name'], 'tasks': objective(dd, b['bundle'])})
        sq_out = []
        for r, t in zip(squads, wrap.get(SQUAD, [])):
            host = o.tag(t)
            sp = []
            if host and len(host) > 0x544:
                rd = o.tag(u32(host, 0x540))
                sp = spawn(rd) if rd else []
            actors = [n['name'][len(r['name']) + 2:] for n in rows if n['typeId'] == 2 and n['name'].startswith(r['name'] + '__')]
            sq = {'name': r['name'], 'typeIndex': r['typeIndex'], 'spawn': sp, 'transport': transport(r['name'], actors)}
            sq.update(decide(sq, tasks_by_obj, fa, sets, {r_['typeIndex']: r_['name'] for r_ in rows if r_['typeId'] == 41}))       # 'spawn' becomes the spawn centre
            sq_out.append(sq)
        contest(sq_out)
        out[str(b['bundle'])] = {
            'squads': sq_out,
            'objectives': [{'typeIndex': ob['typeIndex'], 'name': ob['name'], 'tasks': [
                {'k': t['k'], 'influencer': t['influencer'], 'name': f"{t['name']:#010x}" if t['name'] is not None else None,
                 'areas': [{'row': m, 'name': names.get(m), 'centre': [round(x, 1) for x in fa[m]['centre']]}
                           for s in t['sets'] for m in sets.get(s, []) if m in fa]} for t in ob['tasks']]} for ob in tasks_by_obj]}
    return out


def report(world, m):
    lines = [f'# {world}: which task each squad\'s own content points at (squadmap.py)', '']
    for bk, v in m.items():
        lines.append(f'## bundle {int(bk):#010x}')
        for sq in v['squads']:
            vd = sq['verdict']
            what = f"{vd['task_name']} (objective {vd['objective']}, task {vd['task']}, influencer {vd['influencer']})" if 'task' in vd else '-'
            lines.append(f"- {sq['name']}: {vd['confidence']}: {what}; {vd['why']}; spawn {sq.get('spawn')}")
        lines.append('')
    return '\n'.join(lines)


if __name__ == '__main__':
    from bundlexport import Oracle
    exe, pkg, eboot, exd = sys.argv[1:5]
    o = Oracle(exe, pkg, eboot, os.path.join(exd, '_tags'))
    for world in sys.argv[5:]:
        ex = json.load(open(os.path.join(exd, world + '.json'), encoding='utf-8'))
        m = world_map(o, ex)
        json.dump(m, open(os.path.join(exd, world + '.squadmap.json'), 'w', encoding='utf-8'), indent=1)
        open(os.path.join(exd, world + '.squadmap.txt'), 'w', encoding='utf-8').write(report(world, m))
        n = sum(len(v['squads']) for v in m.values())
        c = {}
        for v in m.values():
            for sq in v['squads']:
                c[sq['verdict']['confidence']] = c.get(sq['verdict']['confidence'], 0) + 1
        print(f'{world}: {n} squads in {len(m)} bundles: {c}')
