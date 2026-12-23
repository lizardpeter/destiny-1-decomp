# SPDX-License-Identifier: GPL-2.0-or-later
"""Replay a tester's mission run from a recording (see recording.py): build a per-phase plan (route,
actions, combat windows) and, in live mode, drive the lab client with it. Standard library only; the
live driver imports tools/ps4_setup/d1-walk.py when it runs and nowhere else.

Button bits are the pad mask the trace's `btn` column carries, exactly as the game's scePadRead returns
it: the fork's OrbisPadButtonDataOffset (src/core/libraries/pad/pad.h). What each button does in the
game, and the keyboard key for it, is d1/PC-CONTROLS.md in the fork (the release layout d1-pc.ini).
"""
import bisect
import json
import math
import os
import subprocess
import sys
import tempfile
import time
from typing import Dict, List, Optional

from . import analysis, recording
from .reader import Event, Sample, iter_records

# OrbisPadButtonDataOffset (fork pad.h)
L3, R3, OPTIONS = 0x2, 0x4, 0x8
UP, RIGHT, DOWN, LEFT = 0x10, 0x20, 0x40, 0x80
L2, R2, L1, R1 = 0x100, 0x200, 0x400, 0x800
TRIANGLE, CIRCLE, CROSS, SQUARE = 0x1000, 0x2000, 0x4000, 0x8000
TOUCHPAD = 0x100000
# `act` bits (PLAYTRACE.md): control 0 = L2/aim (RMB), 1 = R2/fire (LMB), 9 = R3 (MMB), 12 = square (Mouse4)
ACT_AIM, ACT_FIRE, ACT_R3, ACT_SQUARE = 1 << 0, 1 << 1, 1 << 9, 1 << 12
IN_WORLD = 'activity:in_world'

# Tuning, not game data: these are labels for the plan and can be changed per run.
HOLD_MS = 500          # square / triangle held this long: interact / heavy weapon, shorter: reload / swap
TRIGGER_ON = 128       # analog trigger value that counts as held
COMBAT_GAP_MS = 1500   # fire/aim windows closer than this are one combat window
SUPER_SLOP_MS = 120    # a grenade or melee this short, this close to a super is the super's first button
POS_STALE_MS = 1500    # a position older than this is not the spot of an action (the trace lost it)
STICK_ON = 40          # distance from 128 that counts as a stick direction in an open-loop replay

# Button -> keyboard key, as tools/ps4_setup/d1_keys.py names them. 'pc' is the release layout
# (PC-CONTROLS.md; the face buttons also work on the numpad with or without D1_PC_LAYOUT); 'lab' is the
# default pad keys of d1-pad.ps1 (Q/U = L1/R1, E/O = L2/R2). None: no key known for it in that map (the lab
# map has no L3 key), so live mode logs and skips it. LShiftKey, LControlKey, MouseLeft and MouseRight are
# d1_keys names (left Shift and Ctrl, posted mouse buttons).
KEYS = {
    'pc': {'jump': 'NumPad2', 'sprint': 'LShiftKey', 'crouch': 'LControlKey', 'reload': 'NumPad4', 'interact': 'NumPad4',
           'melee': 'C', 'grenade': 'Q', 'super': 'F', 'weapon_swap': 'NumPad8', 'heavy': 'NumPad8',
           'ghost': 'Tab', 'options': 'I', 'fire': 'MouseLeft', 'aim': 'MouseRight'},
    'lab': {'jump': 'NumPad2', 'sprint': None, 'crouch': 'NumPad6', 'reload': 'NumPad4', 'interact': 'NumPad4',
            'melee': 'U', 'grenade': 'Q', 'super': 'Q+U', 'weapon_swap': 'NumPad8', 'heavy': 'NumPad8',
            'ghost': None, 'options': 'Return', 'fire': 'O', 'aim': 'E'},
}


def held_actions(s: Sample) -> Dict[str, bool]:
    b = s.btn
    l1, r1 = bool(b & L1), bool(b & R1)
    return {'jump': bool(b & CROSS), 'sprint': bool(b & L3), 'crouch': bool(b & CIRCLE),
            'square': bool(b & SQUARE or s.act & ACT_SQUARE), 'triangle': bool(b & TRIANGLE),
            'super': l1 and r1, 'grenade': l1 and not r1, 'melee': r1 and not l1,
            'ghost': bool(b & TOUCHPAD), 'options': bool(b & OPTIONS)}


def is_fire(s: Sample) -> bool:
    return bool(s.btn & R2 or s.act & ACT_FIRE or s.r2 >= TRIGGER_ON)


def is_aim(s: Sample) -> bool:
    return bool(s.btn & L2 or s.act & ACT_AIM or s.l2 >= TRIGGER_ON)


def _name(raw: str, hold_ms: int) -> str:
    if raw == 'square':
        return 'interact' if hold_ms >= HOLD_MS else 'reload'
    if raw == 'triangle':
        return 'heavy' if hold_ms >= HOLD_MS else 'weapon_swap'
    return raw


class _Seg:
    def __init__(self, ph: dict, t_from: int, t_to: int):
        self.ph, self.t_from, self.t_to = ph, t_from, t_to
        self.routes: List[dict] = []
        self.actions: List[dict] = []
        self.combat: List[dict] = []
        self.samples = 0
        self.readable = 0       # samples with a readable position
        self.down: Dict[str, tuple] = {}       # raw action -> (sample, pos at press, continuing from the phase before)
        self.fire_aim: Optional[dict] = None
        self._last = None                       # last kept point of the open sub-route
        self._pending = None
        self.raw: List[list] = []


def _close_route(g: _Seg):
    if g.routes and g._pending is not None:
        g.routes[-1]['points'].append(g._pending[0])
        g.routes[-1]['times_ms'].append(g._pending[1])
        g.routes[-1]['t_to_ms'] = g._pending[1]
    g._last = g._pending = None


def build_plan(folder: str, min_dist: float = 2.0, from_phase: Optional[int] = None) -> dict:
    """The plan for a recording folder: {'meta', 'segments': [...]}, one segment per phase reached."""
    trace, phases, meta = recording.load_recording(folder)
    end_t = 0
    for rec in iter_records(trace):
        end_t = max(end_t, rec.t)
    segs: List[_Seg] = []
    for i, ph in enumerate(phases):
        t0 = max(ph['t_ms'], 0)
        t1 = phases[i + 1]['t_ms'] if i + 1 < len(phases) else end_t + 1
        if t1 <= 0 or t0 > end_t or t1 <= t0:
            continue
        segs.append(_Seg(ph, t0, t1))
    starts = [g.t_from for g in segs]
    tr = analysis.Tracker()
    state: Optional[str] = None
    cur: Optional[_Seg] = None
    pos, pos_t = None, 0     # last readable (x, y, z, yaw) and its time

    def finish_seg(g: _Seg):
        _close_route(g)
        for raw in list(g.down):
            release(g, raw, g.t_to, continues=True)
        _flush_combat(g, g.t_to, force=True)

    def release(g: _Seg, raw: str, t: int, continues: bool = False):
        s0, p0, cont = g.down.pop(raw)
        hold = max(0, t - s0.t)
        a = {'name': _name(raw, hold), 't_ms': s0.t, 't_offset_ms': s0.t - g.t_from,
             'x': p0[0], 'y': p0[1], 'z': p0[2], 'yaw': p0[3], 'hold_ms': hold}
        if cont:
            a['continuation'] = True     # held since the phase before: no new press at the phase start
        if continues:
            a['continues'] = True        # still held at the phase end: the next phase carries on
        g.actions.append(a)

    def _flush_combat(g: _Seg, t: int, force: bool = False):
        c = g.fire_aim
        if c is not None and (force or t - c['last_t'] > COMBAT_GAP_MS):
            g.fire_aim = None
            g.combat.append({'t_ms': c['t0'], 't_offset_ms': c['t0'] - g.t_from, 'duration_ms': c['last_t'] - c['t0'],
                             **dict(zip(('x', 'y', 'z', 'yaw'), c['pos'] or (None,) * 4)),
                             'mode': 'open-loop replay', 'fire': c['fire'], 'aim': c['aim'],
                             'raw_fields': 'dt btn lx ly rx ry l2 r2 act mdx mdy', 'raw': c['raw']})

    for rec in iter_records(trace):
        if isinstance(rec, Event):
            tr.feed(rec)
            if rec.kind == 'state':
                state = rec.text.strip()
            continue
        m = tr.feed(rec)
        s = rec
        if s.x is not None and s.y is not None and s.z is not None:
            pos, pos_t = (s.x, s.y, s.z, s.yaw), s.t
        elif pos is not None and s.t - pos_t > POS_STALE_MS:
            pos = None
        k = bisect.bisect_right(starts, s.t) - 1
        g = segs[k] if k >= 0 and s.t < segs[k].t_to else None
        if g is not cur:
            carry = []
            if cur is not None:
                now = held_actions(s) if g is not None else {}
                carry = [r for r in cur.down if now.get(r)]
                finish_seg(cur)
            cur = g
            if g is not None and pos is not None:
                for r in carry:
                    g.down[r] = (s, pos, True)
        if g is None:
            continue
        g.samples += 1
        g.readable += s.x is not None
        if m is not None and state in (None, IN_WORLD):
            if m.split or m.gap or not g.routes or g._last is None:
                _close_route(g)
                g.routes.append({'points': [], 'times_ms': [], 't_from_ms': s.t, 't_to_ms': s.t})
                g.routes[-1]['points'].append([s.x, s.y, s.z])
                g.routes[-1]['times_ms'].append(s.t)
                g._last = (s.x, s.y, s.z)
            elif math.dist(g._last, (s.x, s.y, s.z)) >= min_dist:
                g.routes[-1]['points'].append([s.x, s.y, s.z])
                g.routes[-1]['times_ms'].append(s.t)
                g.routes[-1]['t_to_ms'] = s.t
                g._last, g._pending = (s.x, s.y, s.z), None
            else:
                g._pending = ([s.x, s.y, s.z], s.t)
        play = state in (None, IN_WORLD)
        held = held_actions(s) if play and pos is not None else {}
        for raw, on in held.items():
            if on and raw not in g.down:
                g.down[raw] = (s, pos, False)
        for raw in [r for r in g.down if not held.get(r, False)]:
            release(g, raw, s.t)
        if play:
            fire, aim = is_fire(s), is_aim(s)
            c = g.fire_aim
            if c is None and (fire or aim):
                c = g.fire_aim = {'t0': s.t, 'last_t': s.t, 'pos': pos, 'fire': False, 'aim': False, 'raw': []}
            if c is not None:
                if fire or aim:
                    c['last_t'] = s.t
                c['fire'] |= fire
                c['aim'] |= aim
                c['raw'].append([s.t - c['t0'], s.btn, s.lx, s.ly, s.rx, s.ry, s.l2, s.r2, s.act, s.mdx, s.mdy])
                _flush_combat(g, s.t)
    if cur is not None:
        finish_seg(cur)
    out = []
    for g in segs:
        g.actions.sort(key=lambda a: a['t_ms'])
        _drop_super_flicker(g.actions)
        for a in g.actions:
            a['in_combat'] = any(c['t_ms'] <= a['t_ms'] <= c['t_ms'] + c['duration_ms'] for c in g.combat)
        if from_phase is not None and g.ph['phase'] < from_phase:
            continue
        out.append({'phase': g.ph['phase'], 'name': g.ph['name'], 'region': g.ph['region'],
                    't_from_ms': g.t_from, 't_to_ms': g.t_to, 'samples': g.samples,
                    'readable_samples': g.readable,
                    'routes': [dict(r, length_m=round(sum(math.dist(a, b) for a, b in zip(r['points'], r['points'][1:])), 1))
                               for r in g.routes if r['points']],
                    'actions': g.actions, 'combat': g.combat})
    return {'meta': meta, 'min_dist': min_dist, 'segments': out}


def _drop_super_flicker(actions: List[dict]):
    sup = [a['t_ms'] for a in actions if a['name'] == 'super']
    actions[:] = [a for a in actions if not (a['name'] in ('grenade', 'melee') and a['hold_ms'] < SUPER_SLOP_MS
                                              and any(abs(a['t_ms'] - t) <= SUPER_SLOP_MS for t in sup))]


def plan_lines(plan: dict, raw: bool = False) -> List[str]:
    """The dry-run output: one JSON object per line."""
    L = [json.dumps({'type': 'plan', 'meta': plan['meta'], 'segments': len(plan['segments']),
                     'min_dist': plan['min_dist']})]
    for i, g in enumerate(plan['segments']):
        L.append(json.dumps({'type': 'segment', 'index': i, 'phase': g['phase'], 'name': g['name'],
                             'region': g['region'], 't_from_ms': g['t_from_ms'], 't_to_ms': g['t_to_ms'],
                             'routes': len(g['routes']), 'route_points': sum(len(r['points']) for r in g['routes']),
                             'actions': len(g['actions']), 'combat': len(g['combat']),
                             'readable_samples': g['readable_samples'], 'samples': g['samples'],
                             **({'note': 'no readable position in this phase: no route, actions and combat have no spot'}
                                if not g['readable_samples'] else {})}))
        for r in g['routes']:
            L.append(json.dumps({'type': 'route', 'phase': g['phase'], 'points': len(r['points']),
                                 'start': r['points'][0], 'end': r['points'][-1], 'length_m': r['length_m'],
                                 't_from_ms': r['t_from_ms'], 't_to_ms': r['t_to_ms']}))
        for a in g['actions']:
            L.append(json.dumps(dict(a, type='action', phase=g['phase'])))
        for c in g['combat']:
            d = dict(c, type='combat', phase=g['phase'], samples=len(c['raw']))
            if not raw:
                d.pop('raw')
            L.append(json.dumps(d))
    return L


def counts(plan: dict) -> List[dict]:
    return [{'phase': g['phase'], 'route_points': sum(len(r['points']) for r in g['routes']),
             'routes': len(g['routes']), 'actions': len(g['actions']), 'combat': len(g['combat'])}
            for g in plan['segments']]


# ---- live driving (needs the lab; never run by the tests) --------------------------------------

PS4_SETUP = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'ps4_setup')
WALK = os.path.join(PS4_SETUP, 'd1-walk.py')
WALK_STATES = ('sprint', 'crouch')    # held while the walker moves, never a blocking press of their own


class LiveError(Exception):
    """A live run cannot start or must stop (no emulator window, --max-minutes reached)."""


def walk_spans(actions: List[dict]) -> List[tuple]:
    """(name, t_from_ms, t_to_ms) for the walk-state actions (sprint, crouch) of a phase."""
    return [(a['name'], a['t_ms'], a['t_ms'] + a['hold_ms']) for a in actions if a['name'] in WALK_STATES]


def chunk_states(spans: List[tuple], t0: int, t1: int) -> List[str]:
    """The walk states to hold over a route leg [t0, t1]: those held for at least half of it."""
    need = max(1, (t1 - t0) // 2)
    return sorted({n for n, a, b in spans if min(b, t1) - max(a, t0) >= need})


class Live:
    """Drives the client with d1-walk's own primitives: native position and facing reads, pad keys
    posted to the emulator window. Imported lazily because d1-walk loads the Windows memory helper."""

    def __init__(self, opts: dict):
        import importlib.util
        if PS4_SETUP not in sys.path:
            sys.path.insert(0, PS4_SETUP)
        import d1_keys
        self.k = d1_keys
        try:
            has_window = d1_keys._window()
        except Exception as e:
            raise LiveError('cannot look for the emulator window: %s' % e)
        if not has_window:
            raise LiveError('no emulator window (shadPS4) found; start the game first')
        spec = importlib.util.spec_from_file_location('d1_walk_live', WALK)
        self.w = importlib.util.module_from_spec(spec)
        sys.modules[spec.name] = self.w
        spec.loader.exec_module(self.w)
        self.w.POST = True
        self.c = self.w.Client()
        self.c.native_unit = True
        self.o = opts
        self.keys = KEYS[opts.get('keys', 'pc')]
        self.held: list = []
        mins = opts.get('max_minutes')
        self.deadline = time.time() + mins * 60 if mins else None

    def check(self):
        if self.deadline and time.time() > self.deadline:
            raise LiveError('--max-minutes reached')

    def hold(self, key: str):
        h = self.k.Held(key, post=True)
        self.held.append(h)
        return h

    def release(self, h):
        h.release()
        if h in self.held:
            self.held.remove(h)

    def release_all(self):
        """Let go of every key and mouse button still down (also after Ctrl-C)."""
        for h in list(self.held):
            try:
                self.release(h)
            except Exception as e:
                print('release failed: %s' % e, flush=True)

    def here(self):
        try:
            return tuple(self.w.position(self.c, [], None))
        except Exception:
            return None

    def turn_to(self, yaw: float):
        sign = float(self.o.get('turn_sign') or 1)
        rate = (self.o.get('turn_rate') or 3.5) / 1000.0
        yaw += self.o.get('yaw_offset', 0.0)
        for _ in range(6):
            h = self.w.facing(self.c, [])
            err = self.w.wrap(yaw - h)
            if abs(err) < 0.15:
                return
            self.w.pad('Hold:%s:%d' % ('L' if (err < 0) == (sign > 0) else 'J', int(min(900, abs(err) / rate))))

    def walk(self, points: List[list], states=()):
        """Walk a route leg with d1-walk; `states` (sprint, crouch) are held for the whole leg."""
        self.check()
        if len(points) < 2:
            return
        held = []
        try:
            for n in states:
                if self.keys.get(n):
                    held.append(self.hold(self.keys[n]))
                else:
                    print('skip %s: no postable key in the %s map' % (n, self.o.get('keys', 'pc')), flush=True)
            fd, tmp = tempfile.mkstemp(suffix='.json')
            try:
                with os.fdopen(fd, 'w') as f:
                    json.dump(points, f)
                cmd = [sys.executable, '-I', WALK, '--native-unit', '--memory-facing', '--post', '--route', tmp,
                       '--max-seconds', str(self.o.get('walk_seconds', 120))]
                for flag, key in (('--turn-sign', 'turn_sign'), ('--turn-rate', 'turn_rate')):
                    if self.o.get(key) is not None:
                        cmd += [flag, str(self.o[key])]
                subprocess.run(cmd, stdin=subprocess.DEVNULL, check=False)
            finally:
                os.unlink(tmp)
        finally:
            for h in held:
                self.release(h)

    def press(self, name: str, hold_ms: int):
        k = self.keys.get(name)
        if not k:
            print('skip %s: no postable key in the %s map' % (name, self.o.get('keys', 'pc')), flush=True)
            return
        self.w.pad('Hold:%s:%d' % (k, max(80, hold_ms)), gap=0)

    def action(self, a: dict):
        self.check()
        if a['name'] in WALK_STATES or a.get('continuation'):
            return                  # a walk state is applied during the legs; a continued hold is already down
        if a['yaw'] is not None:
            self.turn_to(a['yaw'])
        self.press(a['name'], a['hold_ms'])

    def combat(self, c: dict):
        """Open loop: the raw stream in 250 ms slices. Sticks become W/A/S/D, buttons their keys.
        Fire and aim stay down while the stream holds them. Look (right stick, mouse counts) is not
        reproduced."""
        raw, slice_ms, t0 = c['raw'], 250, time.time()
        times = [x[0] for x in raw]
        down = {}       # fire/aim -> held handle
        try:
            for t in range(0, c['duration_ms'] + 1, slice_ms):
                self.check()
                r = raw[max(0, bisect.bisect_right(times, t) - 1)]
                btn, lx, ly = r[1], r[2], r[3]
                for nm, on in (('fire', r[7] >= TRIGGER_ON or btn & R2 or r[8] & ACT_FIRE), ('aim', r[6] >= TRIGGER_ON or btn & L2 or r[8] & ACT_AIM)):
                    if on and nm not in down and self.keys.get(nm):
                        down[nm] = self.hold(self.keys[nm])
                    elif not on and nm in down:
                        self.release(down.pop(nm))
                ks = [k for k, on in (('W', ly < 128 - STICK_ON), ('S', ly > 128 + STICK_ON),
                                      ('A', lx < 128 - STICK_ON), ('D', lx > 128 + STICK_ON)) if on]
                for bit, nm in ((CROSS, 'jump'), (L1, 'grenade'), (R1, 'melee'), (SQUARE, 'reload')):
                    if btn & bit and self.keys.get(nm):
                        ks.append(self.keys[nm])
                if ks:
                    self.w.pad('Hold:%s:%d' % ('+'.join(dict.fromkeys(ks)), slice_ms), gap=0)
                time.sleep(max(0.0, t0 + (t + slice_ms) / 1000.0 - time.time()))
        finally:
            for h in down.values():
                self.release(h)

    def wait_for(self, start, radius: float, timeout: float):
        end = time.time() + timeout
        while time.time() < end:
            self.check()
            p = self.here()
            if p and math.dist(p[:2], start[:2]) <= radius:
                return True
            time.sleep(1.0)
        print('timeout waiting for the next phase start', flush=True)
        return False


# reload/interact and swap/heavy are one button, named by how long it was held in a phase
FAMILY = {'reload': 'square', 'interact': 'square', 'weapon_swap': 'triangle', 'heavy': 'triangle'}


def merge_continuations(plan: dict) -> dict:
    """A press held across a phase boundary is one press: the first phase's action (`continues`) takes
    the hold time of the next phase's `continuation` action of the same name family, which is then
    skipped. Returns a copy; the plan is not changed."""
    segs = [dict(g, actions=[dict(a) for a in g['actions']]) for g in plan['segments']]
    for g, nxt in zip(segs, segs[1:]):
        for a in g['actions']:
            if a.get('continues') and a['name'] not in WALK_STATES:
                for b in nxt['actions']:
                    if b.get('continuation') and FAMILY.get(b['name'], b['name']) == FAMILY.get(a['name'], a['name']) and not b.get('merged'):
                        a['hold_ms'] += b['hold_ms']
                        b['merged'] = True
                        break
    return dict(plan, segments=segs)


def run_live(plan: dict, opts: dict) -> int:
    """Drive the lab client through the plan. Returns an exit code; raises LiveError when the run
    cannot start or must stop. Ctrl-C and any stop release every held key and mouse button first."""
    lv = Live(opts)
    radius = opts.get('radius', 1.5)
    plan = merge_continuations(plan)
    try:
        prev = False
        for g in plan['segments']:
            first = g['routes'][0]['points'][0] if g['routes'] else None
            if prev and first:
                lv.wait_for(first, opts.get('arrive_radius', 15.0), opts.get('phase_timeout', 90.0))
            prev = True
            print('phase %d %s' % (g['phase'], g['name']), flush=True)
            spans = walk_spans(g['actions'])
            for r in g['routes']:
                ev = [dict(a, kind='action') for a in g['actions']
                      if not a['in_combat'] and a['name'] not in WALK_STATES and r['t_from_ms'] <= a['t_ms'] <= r['t_to_ms']]
                ev += [dict(c, kind='combat') for c in g['combat'] if r['t_from_ms'] <= c['t_ms'] <= r['t_to_ms']]
                ev.sort(key=lambda e: e['t_ms'])
                pts, times, cur = r['points'], r['times_ms'], 0
                for e in ev:
                    idx = cur if e['x'] is None else min(range(cur, len(pts)), key=lambda k: math.dist(pts[k][:2], (e['x'], e['y'])))
                    lv.walk(pts[cur:idx + 1], chunk_states(spans, times[cur], times[idx]))
                    cur = idx
                    here = lv.here()
                    if here and e['x'] is not None and math.dist(here[:2], (e['x'], e['y'])) > radius * 3:
                        print('not at the %s spot (%.1f m); doing it here' % (e.get('name', 'combat'),
                                                                              math.dist(here[:2], (e['x'], e['y']))), flush=True)
                    lv.action(e) if e['kind'] == 'action' else lv.combat(e)
                lv.walk(pts[cur:], chunk_states(spans, times[cur], times[-1]))
            if not g['routes']:       # no readable position in this phase: replay its combat where we stand
                for c in g['combat']:
                    lv.combat(c)
        return 0
    except KeyboardInterrupt:
        print('interrupted: releasing held keys', flush=True)
        return 130
    finally:
        lv.release_all()
