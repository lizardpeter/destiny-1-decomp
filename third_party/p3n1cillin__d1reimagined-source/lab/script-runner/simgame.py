# SPDX-License-Identifier: GPL-2.0-or-later
"""Offline: a world driven end to end by the runner with a simulated game that also models what the 56578 client does
with named members, command scripts and passenger seats, as read from its code (the activity host side is
#1152). Nothing here says anything works in game; one rule below is already known to differ (a
switched-off dropship stayed in the world).

    python3 simgame.py SCRIPTS_FOLDER ACTIVITY EXPORT_JSON    (EXPORT_JSON: game data, kept outside the repository)

The model (each rule cites the client function it stands for):
- squad with bodies (roster > 0): alive (count = bodies) 1 s after placement, dead `fight` s later (the player).
- squad placed with roster 0 (members_from_actors): no bodies of its own; its count is its members' units.
- member row placed+enabled, new incarnation: its unit is made 0.5 s later (0x1be140), unless a passenger seat named it
  (its vehicle ref, 0x408830) and the vehicle has no unit yet: then made once the vehicle has one.
- member placement: the new unit starts at that path marker (0x1bcf40); recorded only.
- command script with a new cookie on a member with a unit: runs order by order (0x1be5c0); snap_to at once, move_to
  takes the path's time between the markers, sleep its seconds; reports (incarnation, cookie, pc) on each change.
- member disabled: its unit is removed (0x1bcd60 -> 0x1bcae0): the squad's count drops.
- passenger seat: a new generation naming a member is committed (reported) 0.5 s after both units exist; naming no one,
  0.5 s after the new state (0x408b80 / 0x408fd0). A unit riding is not reachable by the player; a dropped Walker dies
  `fight` s after the drop.
- triggers fire `walk` s after arming; armed interactables are used 3 s after arming; player monitors report a player
  for monitor names in `monitored` (the cheese volumes: none by default)."""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from d1script.runtime import Runtime  # noqa: E402
from d1script import natives as N  # noqa: E402

os.environ.setdefault('D1S_DELETE_NEW_INCARNATION', '1')
os.environ.setdefault('D1S_OBJECTIVE_PROGRESS', '1')
os.environ.setdefault('D1S_SEQUENCE_CONTENT', '1')
os.environ.setdefault('D1S_SQUAD_STATE', '1')
os.environ.setdefault('D1S_ROSTER_NAMED', '1')
os.environ.setdefault('D1S_DEFAULT_ORDERS', '1')


def run(scripts, activity, export, seconds=3600, fight=8, walk=3, verbose=False):
    outs = []
    logs = []
    rt = Runtime(outs.append, lambda t: logs.append((tick[0] / 10, t)))
    tick = [0]
    pp = export.replace('.json', '.paths.json')
    paths = json.load(open(pp))['bundles'] if os.path.exists(pp) else {}

    def path_times(ref):
        p = paths.get(str(ref['bundle']), {}).get(str(ref['typeIndex']))
        return p['markers'] if p else None

    rt.handle({'type': 'hello', 'proto': 1, 'build': '56578', 'activity': activity, 'bundles_path': export, 'tick_hz': 10}, scripts)
    rt.handle({'type': 'start'}, scripts)
    rt.handle({'type': 'player_spawned', 'key': '1'}, scripts)
    squads = {}       # (bundle, idx) -> {'at', 'bodies', 'count', 'killed_at'}
    trig, inter = {}, {}
    actors = {}       # (bundle, idx) -> {'inc', 'enabled', 'unit', 'make_at', 'vehicle', 'script', 'pc', 'cookie', 'busy_until', 'last'}
    seats = {}        # (bundle, idx) -> {'gen', 'ref', 'commit_at', 'committed'}
    events = []

    def name_of(b, ty, ix):
        for (bb, n), nat in rt.by_name.items():
            if nat.row and bb == b and nat.row == (ty, ix):
                return n
        return f'{b:#x}/{ty}/{ix}'

    def squad_of_actor(key):
        nm = name_of(key[0], 2, key[1])
        base = nm.split('__')[0]
        sq = rt.find_native(key[0], base, N.Squad)
        return (key[0], sq.row[1]) if sq and sq.row else None

    def report_squad(sk):
        s = squads.get(sk)
        if s is None:
            return
        n = s['bodies'] + sum(1 for ak, a in actors.items() if a['unit'] and squad_of_actor(ak) == sk)
        if n != s['count']:
            s['count'] = n
            rt.handle({'type': 'squad_alive', 'bundle': sk[0], 'type_index': sk[1], 'count': n}, scripts)

    def report_actor(ak):
        a = actors[ak]
        st = (a['inc'], a['cookie'], a['pc'], False)
        if st != a['last']:
            a['last'] = st
            rt.handle({'type': 'actor_state', 'bundle': ak[0], 'type_index': ak[1], 'generation': st[0], 'cookie': st[1],
                       'pc': st[2], 'failed': False}, scripts)

    def consume():
        t = tick[0]
        while outs:
            m = outs.pop(0)
            ty = m['type']
            if ty == 'rows':
                for c in m['changes']:
                    it, k, st = c['item'], c['kind'], c['state']
                    key = (it['bundle'], it['typeIndex'])
                    if k == 'squad' and st.get('placedAt') is not None:
                        roster = st.get('roster')
                        bodies = sum(roster) if roster else int(st.get('bodies', 3) or 0)
                        old = squads.get(key)
                        if old is None or st.get('wave', 0) != old.get('wave'):
                            squads[key] = {'at': t, 'bodies': 0, 'want': bodies, 'count': 0, 'wave': st.get('wave', 0)}
                            events.append((t / 10, 'place', name_of(key[0], 1, key[1]), f'roster {roster}'))
                    elif k == 'actor':
                        a = actors.setdefault(key, {'inc': 0, 'enabled': False, 'unit': False, 'make_at': None, 'vehicle': None,
                                                    'script': None, 'pc': 0, 'cookie': 0, 'busy_until': None, 'last': None,
                                                    'placement': None})
                        if st.get('incarnation', 0) != a['inc']:
                            if a['unit']:
                                a['unit'] = False   # +4 keep would leave it; our runner never re-incarnates a live unit
                            a['inc'] = st.get('incarnation', 0)
                            a['make_at'] = t + 5
                            a['placement'] = st.get('placement')
                            events.append((t / 10, 'member on', name_of(key[0], 2, key[1]),
                                           f"incarnation {a['inc']}, placement {st.get('placement')}"))
                        a['enabled'] = st.get('enabled', True)
                        if not a['enabled'] and a['unit']:
                            a['unit'] = False
                            events.append((t / 10, 'member off', name_of(key[0], 2, key[1]), 'unit removed'))
                            sk = squad_of_actor(key)
                            if sk:
                                report_squad(sk)
                        cs = st.get('commandScript')
                        if cs and cs['cookie'] != a['cookie']:
                            a['script'], a['pc'], a['cookie'] = cs['atoms'], cs.get('pc', 0), cs['cookie']
                            a['busy_until'] = None
                            events.append((t / 10, 'program', name_of(key[0], 2, key[1]),
                                           ', '.join(f"{x['atom']}{(x.get('marker'),) if 'marker' in x else ''}" for x in cs['atoms'])))
                            report_actor(key)
                    elif k == 'passenger':
                        s = seats.setdefault(key, {'gen': 0, 'ref': None, 'commit_at': None, 'committed': None})
                        s['gen'], s['ref'], s['commit_at'] = st['generation'], st.get('passenger'), None
                        events.append((t / 10, 'seat', name_of(key[0], 37, key[1]), f"generation {s['gen']}: {s['ref']}"))
                        if s['ref']:
                            ak = (s['ref']['bundle'], s['ref']['typeIndex'])
                            actors.setdefault(ak, {'inc': 0, 'enabled': False, 'unit': False, 'make_at': None, 'vehicle': None,
                                                   'script': None, 'pc': 0, 'cookie': 0, 'busy_until': None, 'last': None,
                                                   'placement': None})['vehicle'] = key
                    elif k == 'playerTrigger' and st.get('enabled'):
                        trig[key] = t
                    elif k == 'object' and st.get('interactable'):
                        inter[key] = t
                    elif k == 'playerObjective':
                        events.append((t / 10, 'objective', name_of(key[0], 32, key[1]), st['state']))
            elif ty in ('phase', 'activity_complete', 'ended', 'error'):
                events.append((t / 10, ty, m.get('name') or m.get('text', ''), m.get('index', '')))
            elif ty == 'log' and m.get('missing'):
                events.append((t / 10, 'missing', m['missing'], ''))

    def vehicle_unit(seat_key):
        # skiff_passenger's definition names the dropship member (2/6 in the blast): the vehicle
        veh = {(0x634863C2, 21): (0x634863C2, 6)}.get(seat_key)
        return actors.get(veh, {}).get('unit') if veh else False

    consume()
    for t in range(1, seconds * 10):
        tick[0] = t
        for key, s in list(squads.items()):
            if s['want'] and t - s['at'] == 10:
                s['bodies'] = s['want']
                report_squad(key)
            if s['bodies'] and t - s['at'] == 10 + fight * 10:
                s['bodies'] = 0
                report_squad(key)
        for ak, a in actors.items():
            if a['make_at'] is not None and t >= a['make_at'] and a['enabled'] and not a['unit']:
                if a['vehicle'] is not None and not vehicle_unit(a['vehicle']):
                    continue        # 0x1be140: a passenger is made only once its vehicle has a unit
                a['unit'], a['make_at'] = True, None
                events.append((t / 10, 'unit', name_of(ak[0], 2, ak[1]), 'made' + (' (for its vehicle)' if a['vehicle'] else '')))
                report_actor(ak)
                sk = squad_of_actor(ak)
                if sk:
                    report_squad(sk)
            if a['unit'] and a['script'] and a['pc'] < len(a['script']):
                at = a['script'][a['pc']]
                if a['busy_until'] is None:
                    if at['atom'] == 'move_to':
                        times = path_times(at['path']) or [0]
                        prev = at['marker'] - 1 if at['marker'] > 0 else 0
                        dt = max(0.1, times[min(at['marker'], len(times) - 1)] - times[min(prev, len(times) - 1)])
                        a['busy_until'] = t + int(dt * 10)
                    elif at['atom'] == 'sleep':
                        a['busy_until'] = t + int(at['seconds'] * 10)
                    else:
                        a['busy_until'] = t
                if t >= a['busy_until']:
                    a['pc'] += 1
                    a['busy_until'] = None
                    report_actor(ak)
        for sk, s in seats.items():
            ready = (s['ref'] is None) or (vehicle_unit(sk) and actors.get((s['ref']['bundle'], s['ref']['typeIndex']), {}).get('unit'))
            if ready and s['committed'] != (s['gen'], json.dumps(s['ref'])):
                if s['commit_at'] is None:
                    s['commit_at'] = t + 5
                elif t >= s['commit_at']:
                    s['committed'] = (s['gen'], json.dumps(s['ref']))
                    if s['ref'] is None:
                        # the drop: the rider is out; the player kills the Walker `fight` s later
                        for ak, a in actors.items():
                            if a['vehicle'] == sk and a['unit']:
                                a['vehicle'] = None
                                a['killed_at'] = t + fight * 10
                                events.append((t / 10, 'dropped', name_of(ak[0], 2, ak[1]), ''))
                    rt.handle({'type': 'passenger_state', 'bundle': sk[0], 'type_index': sk[1], 'generation': s['gen'],
                               'passenger': s['ref']}, scripts)
        for ak, a in actors.items():
            if a.get('killed_at') is not None and t >= a['killed_at'] and a['unit']:
                a['unit'], a['killed_at'] = False, None
                events.append((t / 10, 'killed', name_of(ak[0], 2, ak[1]), ''))
                sk = squad_of_actor(ak)
                if sk:
                    report_squad(sk)
        for key, at in list(trig.items()):
            if t - at == walk * 10:
                rt.handle({'type': 'trigger', 'bundle': key[0], 'type_index': key[1]}, scripts)
                del trig[key]
        for key, at in list(inter.items()):
            if t - at == 30:
                nat = rt.natives.get((key[0], 4, key[1]))
                h = N.fnv1(nat.name.split('.')[-1]) if nat else 0
                rt.handle({'type': 'interaction', 'names': [h]}, scripts)
                del inter[key]
        rt.handle({'type': 'tick', 'now': t}, scripts)
        consume()
        if rt.ended:
            break
    return rt, events, logs


if __name__ == '__main__':
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    rt, ev, logs = run([sys.argv[1]], sys.argv[2], sys.argv[3])
    show = {'phase', 'activity_complete', 'ended', 'error', 'missing', 'member on', 'member off', 'program', 'seat', 'unit',
            'dropped', 'killed'}
    for e in ev:
        if e[1] in show:
            print(f'{e[0]:7.1f}s  {e[1]:12} {e[2]}  {e[3]}')
    print('unresolved:', len(rt.unresolved))
