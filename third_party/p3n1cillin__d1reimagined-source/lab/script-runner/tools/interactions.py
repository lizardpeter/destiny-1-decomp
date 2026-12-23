# SPDX-License-Identifier: GPL-2.0-or-later
"""where people USED things (deployed the Ghost, opened a door, picked up a relic) in the recorded runs, for bots
and the lab walker:   py tools/interactions.py [RUN ...]      (default: every run in training/runs)

For each interaction the client reported (incident 3569, INCIDENT_INTERACTION in the activity host's state.rs, build
56578) it takes the last Square hold that ended before it (inputs.csv), where the Guardian stood and faced during the
hold (track.csv), and how long after the release the game reported the use (the Ghost's animation). One line each in
brain/<world>.interactions.csv (rewritten from all runs each time):
    world, run, t, x, y, z, yaw, hold_s, report_after_s
Values are observations of one person's runs: test targets for the walker and bots, not constants."""
import csv, glob, math, os, sys

HERE = os.path.dirname(os.path.abspath(__file__)); MOD = os.path.dirname(HERE)
RUNS = os.path.join(MOD, 'training', 'runs')
INTERACTION = 3569      # d1-activity-host state.rs INCIDENT_INTERACTION
USE_BUTTON = 'pad.square'


def floats(row, keys):
    try:
        return [float(row[k]) for k in keys]
    except (ValueError, KeyError):
        return None


def scan(rd):
    run = os.path.basename(rd)
    try:
        ev = list(csv.DictReader(open(os.path.join(rd, 'events.csv'), encoding='utf-8')))
        inp = list(csv.DictReader(open(os.path.join(rd, 'inputs.csv'), encoding='utf-8')))
        tr = list(csv.DictReader(open(os.path.join(rd, 'track.csv'), encoding='utf-8')))
    except OSError:
        return []
    uses = sorted({float(e['t']) for e in ev if e.get('kind') == 'incident'
                   and e.get('detail', '').strip() == f'incident {INTERACTION} reported by the client'})
    holds, down = [], None
    for r in inp:
        if r.get('control') != USE_BUTTON:
            continue
        t = float(r['t'])
        if r.get('value') == '1':
            down = t
        elif down is not None:
            holds.append((down, t)); down = None
    out = []
    for tu in uses:
        h = [x for x in holds if x[1] <= tu and tu - x[1] < 12]
        if not h:
            continue
        s, e = h[-1]
        pts = [p for p in (floats(r, ('t', 'x', 'y', 'z')) for r in tr if r.get('world') not in (None, '', 'unknown')) if p and s <= p[0] <= e]
        if not pts:
            continue
        world = next(r['world'] for r in tr if floats(r, ('t',)) and s <= float(r['t']) <= e)
        yaws = [float(r['yaw']) for r in tr if r.get('yaw') not in (None, '') and s <= float(r['t']) <= e]
        yaw = math.atan2(sum(math.sin(a) for a in yaws), sum(math.cos(a) for a in yaws)) if yaws else ''
        x, y, z = (sum(p[i] for p in pts) / len(pts) for i in (1, 2, 3))
        out.append({'world': world, 'run': run, 't': round(tu, 2), 'x': round(x, 2), 'y': round(y, 2), 'z': round(z, 2),
                    'yaw': '' if yaw == '' else round(yaw, 3), 'hold_s': round(e - s, 2), 'report_after_s': round(tu - e, 2)})
    return out


def main():
    dirs = [os.path.join(RUNS, a) for a in sys.argv[1:]] or sorted(glob.glob(os.path.join(RUNS, '*')))
    found = [u for d in dirs for u in scan(d)]
    by = {}
    for u in found:
        by.setdefault(u['world'], []).append(u)
    for world, us in by.items():
        p = os.path.join(MOD, 'brain', f'{world}.interactions.csv')
        with open(p, 'w', newline='', encoding='utf-8') as f:
            w = csv.DictWriter(f, fieldnames=list(us[0])); w.writeheader(); w.writerows(us)
        print(f'{world}: {len(us)} interaction(s) -> {p}')
        for u in us:
            print(f"  {u['run']} t {u['t']}: at {u['x']} {u['y']} {u['z']} yaw {u['yaw']}, held {u['hold_s']} s, reported {u['report_after_s']} s after")
    if not found:
        print('no interactions found in', len(dirs), 'run(s)')


if __name__ == '__main__':
    main()
