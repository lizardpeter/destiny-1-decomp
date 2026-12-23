# SPDX-License-Identifier: GPL-2.0-or-later
"""Strike routes: which of your own recorded walks the bots follow in a world.

  route_for(world)  -> a brainsrun route spec ('RUN[:T0:T1][+RUN2[:T0:T1]...]', training/runs/RUN/track.csv) or None
  python routes.py [WORLD]   lists what it would use

Order: routes.json beside this file ({"world": "spec"}, pinned by hand - Devil's Lair joins six recordings), else the
longest walk in that world among your recordings (at least MIN_M metres along it; the recorder writes them while you
play a strike, see matchbots.py), as RUN:T0:T1. Every player's recordings, and so their routes, stay on their own PC.
A small cache (routes-cache.json) keeps each recording's walks by its file time, so a new recording is read once."""
import csv, json, math, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
MOD = os.path.dirname(HERE)
RUNS = os.path.join(MOD, 'training', 'runs')
PINNED = os.path.join(HERE, 'routes.json')
CACHE = os.path.join(HERE, 'routes-cache.json')
MIN_M = 300.0


def _walks(track):
    """{world: [t0, t1, metres walked]} - the longest unbroken stretch per world in one recording (a gap of 15 m+ or
    a (0, 0, 0) row - no body - ends a stretch)."""
    out, cur = {}, None
    try:
        rows = csv.DictReader(open(track, encoding='utf-8'))
        for r in rows:
            try:
                w, t = r['world'], float(r['t'])
                p = (float(r['x']), float(r['y']), float(r['z']))
            except (KeyError, ValueError, TypeError):
                continue
            if abs(p[0]) + abs(p[1]) < 1.0:
                cur = None
                continue
            if cur is None or cur[0] != w or math.dist(p, cur[3]) > 15.0:
                cur = [w, t, 0.0, p, t]
            else:
                cur[2] += math.dist(p, cur[3])
                cur[3], cur[4] = p, t
            best = out.get(w)
            if best is None or cur[2] > best[2]:
                out[w] = [cur[1], cur[4], cur[2]]
    except OSError:
        pass
    return out


def recordings():
    """{run: {world: [t0, t1, m]}} for every recording, cached by file time."""
    try:
        cache = json.load(open(CACHE, encoding='utf-8'))
    except (OSError, ValueError):
        cache = {}
    out, dirty = {}, False
    if os.path.isdir(RUNS):
        for run in sorted(os.listdir(RUNS)):
            tr = os.path.join(RUNS, run, 'track.csv')
            if not os.path.isfile(tr):
                continue
            mt = os.path.getmtime(tr)
            c = cache.get(run)
            if not c or c.get('mt') != mt:
                c = {'mt': mt, 'walks': _walks(tr)}
                cache[run] = c
                dirty = True
            out[run] = c['walks']
    if dirty:
        try:
            with open(CACHE + '.tmp', 'w', encoding='utf-8') as f:
                json.dump(cache, f)
            os.replace(CACHE + '.tmp', CACHE)
        except OSError:
            pass
    return out


def route_for(world):
    """(spec, why) for a world: pinned, else your longest walk there, else (None, why)."""
    try:
        pinned = json.load(open(PINNED, encoding='utf-8'))
    except (OSError, ValueError):
        pinned = {}
    if pinned.get(world):
        return pinned[world], 'pinned in routes.json'
    best = None
    for run, walks in recordings().items():
        w = walks.get(world)
        if w and w[2] >= MIN_M and (best is None or w[2] > best[1][2]):
            best = (run, w)
    if best is None:
        return None, f'no recording of yours walks {MIN_M:.0f} m+ in {world} yet (the recorder keeps them while you play it)'
    run, (t0, t1, m) = best
    return f'{run}:{t0:g}:{t1:g}', f'your longest walk there: {m:.0f} m in {run}'


if __name__ == '__main__':
    worlds = sys.argv[1:] or sorted({w for walks in recordings().values() for w in walks})
    for w in worlds:
        spec, why = route_for(w)
        print(f'{w}: {spec} ({why})')
