# SPDX-License-Identifier: GPL-2.0-or-later
"""Offline: drive the runner as d1-activity-host would, with a simulated game. A placed squad is reported alive
(count 3) and then dead `fight` seconds later; an armed player trigger fires `walk` seconds after it is armed.
Prints the phases, objectives and the end. Nothing here says anything works in game."""
import json, sys, collections
sys.path.insert(0, sys.argv[1] if len(sys.argv) > 1 else '.')
from d1script.runtime import Runtime

def run(scripts, activity, export, seconds=1200, fight=8, walk=3, quiet=False):
    outs = []
    rt = Runtime(outs.append, (lambda t: None) if quiet else (lambda t: print('   log:', t)))
    rt.handle({'type': 'hello', 'proto': 1, 'build': '56578', 'activity': activity, 'bundles_path': export, 'tick_hz': 10}, scripts)
    rt.handle({'type': 'start'}, scripts)
    rt.handle({'type': 'player_spawned', 'key': '1'}, scripts)
    squads = {}      # (bundle, idx) -> (placed tick, wave)
    trig = {}        # (bundle, idx) -> armed tick
    events = []
    t = 0
    def consume():
        while outs:
            m = outs.pop(0)
            ty = m['type']
            if ty == 'rows':
                for c in m['changes']:
                    it, k, st = c['item'], c['kind'], c['state']
                    key = (it['bundle'], it['typeIndex'])
                    if k == 'squad' and st.get('placedAt') is not None:
                        squads[key] = t
                    elif k == 'playerTrigger' and st.get('enabled'):
                        trig[key] = t
                    elif k == 'playerObjective':
                        events.append((t / 10, 'objective', rt_name(it), st['state']))
                    elif k == 'lifetime':
                        events.append((t / 10, 'lifetime', st['state'], c.get('wire')))
                    elif k == 'sequence':
                        events.append((t / 10, 'sequence', rt_name(it), ''))
            elif ty in ('phase', 'activity_complete', 'ended', 'error'):
                events.append((t / 10, ty, m.get('name') or m.get('text', ''), m.get('index', '')))
            elif ty == 'log' and m.get('missing'):
                events.append((t / 10, 'missing', m['missing'], ''))
    def rt_name(it):
        for (b, n), nat in rt.by_name.items():
            if nat.row and b == it['bundle'] and nat.row[1] == it['typeIndex'] and nat.row[0] == it['typeId']:
                return n
        return f"{it['bundle']:#x}/{it['typeId']}/{it['typeIndex']}"
    consume()
    for t in range(1, seconds * 10):
        for key, at in list(squads.items()):
            dt = t - at
            if dt == 10:
                rt.handle({'type': 'squad_alive', 'bundle': key[0], 'type_index': key[1], 'count': 3}, scripts)
            elif dt == 10 + fight * 10:
                rt.handle({'type': 'squad_alive', 'bundle': key[0], 'type_index': key[1], 'count': 0}, scripts)
        for key, at in list(trig.items()):
            if t - at == walk * 10:
                rt.handle({'type': 'trigger', 'bundle': key[0], 'type_index': key[1]}, scripts)
                del trig[key]
        rt.handle({'type': 'tick', 'now': t}, scripts)
        consume()
        if rt.ended:
            break
    return rt, events

if __name__ == '__main__':
    scripts, activity, export = sys.argv[2], sys.argv[3], sys.argv[4]
    rt, ev = run([scripts], activity, export)
    for e in ev:
        if e[1] != 'sequence':
            print(f'{e[0]:7.1f}s  {e[1]:18} {e[2]}  {e[3]}')
    print('unresolved:', len(rt.unresolved), rt.unresolved[:8])
    print('notes:', rt.notes[:10])
