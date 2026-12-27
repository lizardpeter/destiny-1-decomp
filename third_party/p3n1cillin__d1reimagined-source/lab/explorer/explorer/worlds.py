# SPDX-License-Identifier: GPL-2.0-or-later
"""The release's own world tables (ps4/fixtures/56578/worlds), and a changed copy of them for one explorer session.

An activity's row in activities.tsv names the world it loads and the slice set (zone number * 8 + state) it starts in. The
explorer writes a copy in which rows of activities that nothing else needs lead to the zones of the atlas, one row each;
everything else (which records a zone has, which are public) stays the release's own. The release's files are only read.
"""
import os, re, shutil

LIFETIME = '16'                 # the record kind without which the server cannot start a zone (generated.rs LIFETIME_TYPE)
# rows to use, in this order: patrols first (free roaming), then stories and quests, then strikes
KINDS = ('ACTIVITY_TYPE_EXPLORE', 'ACTIVITY_TYPE_STORY', 'QUEST', 'QUEST_SOLO', 'ACTIVITY_TYPE_STRIKE', 'Strike')


class TableError(Exception):
    pass


def read(path):
    """(comment lines, column names, rows) of one of the release's tab-separated tables."""
    notes, head, out = [], None, []
    with open(path, encoding='utf-8') as f:
        for line in f:
            line = line.rstrip('\r\n')
            if line.startswith('#') or not line.strip():
                notes.append(line)
            elif head is None:
                head = line.split('\t')
            else:
                out.append(dict(zip(head, line.split('\t'))))
    if head is None:
        raise TableError(f'{os.path.basename(path)} is empty')
    return notes, head, out


def write(path, table):
    notes, head, rows = table
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        for line in [*notes, '\t'.join(head), *('\t'.join(r.get(h, '-') for h in head) for r in rows)]:
            f.write(line + '\n')


class Worlds:
    def __init__(self, folder):
        self.dir = folder
        self.activities = read(os.path.join(folder, 'activities.tsv'))
        self.slices_table = read(os.path.join(folder, 'slice-sets.tsv'))
        self.worlds = {r['world']: r for r in read(os.path.join(folder, 'worlds.tsv'))[2]}
        for name, table, need in (('activities.tsv', self.activities, ('index', 'type', 'world', 'start_region', 'start_public', 'private_start')),
                                  ('slice-sets.tsv', self.slices_table, ('world', 'slice_set', 'valid', 'public', 'descriptor', 'static_bubble', 'global', 'authoritative', 'private'))):
            gone = [c for c in need if c not in table[1]]
            if gone:
                raise TableError(f'{name} of this release has no column {", ".join(gone)}: the explorer needs an update')
        self.slices = {}
        for r in self.slices_table[2]:
            self.slices.setdefault(r['world'], {})[int(r['slice_set'])] = r
        self.bundles = {}
        for r in read(os.path.join(folder, 'bundles.tsv'))[2]:
            life = any(c.split(':')[0] == LIFETIME for c in r['clients'].split())
            self.bundles.setdefault(r['bundle_tag'], []).append((int(r['lookup_bubble']), life))

    def map_of(self, world):
        return self.worlds[world]['destination']

    def can_start(self, world, region):
        """What the server's plan for an activity needs (generated.rs plan): the slice set, valid, with a lifetime record."""
        r = self.slices.get(world, {}).get(region)
        if not r or r['valid'] != '1':
            return False
        tags = [t for k in ('global', 'authoritative', 'private') for t in r[k].split(',') if t != '-']
        return any(life and zone in (-1, region // 8) for t in tags for zone, life in self.bundles.get(t, ()))

    def way(self, map_name, zone, prefer=(), avoid=()):
        """(world, slice set) of a stock start in that zone, or None: the preferred worlds first, private before public."""
        best = None
        for w, r in self.worlds.items():
            if r['destination'] != map_name or w in avoid:
                continue
            for region, s in self.slices.get(w, {}).items():
                if int(s['static_bubble']) != zone or not self.can_start(w, region):
                    continue
                rank = (prefer.index(w) if w in prefer else 90 + (5 if w.startswith('ambient_') else 0), s['public'] == '1', w, region)
                if best is None or rank < best[0]:
                    best = (rank, w, region)
        return best and (best[1], best[2])


def busy_rows(app):
    """Activities the servers treat in a way of their own even with the mission scripts off (hand-made steps and world tables,
    the Crucible, playlists): not for the explorer."""
    out = set()
    d = os.path.join(app, 'ps4', 'fixtures', '56578', 'mission')
    for n in os.listdir(d) if os.path.isdir(d) else ():
        if re.search(r'(steps|world-table).*\.(txt|tsv)$', n):
            with open(os.path.join(d, n), encoding='utf-8', errors='replace') as f:
                for line in f:
                    m = re.match(r'\s*(\d{1,4})[\s:]', line)
                    if m:
                        out.add(int(m.group(1)))
    for p in (os.path.join(app, 'tools', 'launcher', 'session-base.env'), os.path.join(app, 'ps4', 'profiles', 'full-game.env'),
              os.path.join(app, 'ps4', 'profiles', 'lab-base.env')):
        if os.path.isfile(p):
            with open(p, encoding='utf-8', errors='replace') as f:
                for m in re.finditer(r'^\??D1_AH_\w*ACTIVITIES\w*=([\d,]+)\s*$', f.read(), re.M):
                    out |= {int(x) for x in m.group(1).split(',') if x}
    return out


def carriers(worlds, busy):
    """The activity rows the explorer may use, best first."""
    rows = [r for r in worlds.activities[2] if r['type'] in KINDS and r['world'] not in ('-', '') and int(r['index']) not in busy]
    return [int(r['index']) for r in sorted(rows, key=lambda r: (KINDS.index(r['type']), int(r['index'])))]


def session_tables(worlds, picks, out, private=()):
    """The changed copy in folder `out`: `picks` = {activity: (world, slice set)}; the zones of the worlds in `private` are
    no longer public there (their scenario is changed the same way)."""
    if os.path.isdir(out):
        shutil.rmtree(out)
    shutil.copytree(worlds.dir, out)
    notes, head, rows = worlds.activities
    new = []
    for r in rows:
        p = picks.get(int(r['index']))
        if p:
            world, region = p
            s = worlds.slices[world][region]
            r = dict(r, world=world, start_region=str(region), start_source='explorer', private_start=str(region),
                     start_public='0' if world in private else s['public'], status='generated', evidence='explorer session')
        new.append(r)
    write(os.path.join(out, 'activities.tsv'), (notes, head, new))
    if private:
        notes, head, rows = worlds.slices_table
        write(os.path.join(out, 'slice-sets.tsv'), (notes, head, [dict(r, public='0') if r['world'] in private else r for r in rows]))
