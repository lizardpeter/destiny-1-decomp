# SPDX-License-Identifier: GPL-2.0-or-later
"""Crota's End for the bots (raid moon_raid_1): what each part of it asks of a fireteam. raid.py is the clock, the jobs and the shooting; the
Vault's parts are in that file, this one has Crota's, by the names of the raid's own rows (content/generated/raid.json).

  part          what the bots do
  Hellmouth     all of them on the plate until the bridge stands; then they come with you.
  Abyss         with you, from light to light, never long at one lamp (it blows up a while after the first of you came to it). You stand
                about: they go on by themselves and take you along at the end. The plate: everybody on the ground before it.
  the bridge    one on the plate, one at each of its totems; the others kill the Swordbearer, and one of them takes his sword over
                and kills the Gatekeeper. Where you stand nobody else has to: a plate, a totem, and the sword when you go for it.
                Three over there hold the far plate and its totems for who is left.
  the hall      with you, the Shriekers first.
  Ir Yut        two to either side, to its Wizard and its Shrieker, one with you; where you go one fewer goes. Then all at her.
  Crota         at the crystal with you. Boomers, then the Swordbearer. His sword is yours if you go for it: everybody else to his place
                with Crota in sight and heavy ready. You leave it: one of them takes it. The Oversoul is up: everybody shoots it.

Initiative: a part is not waited for. When you have not moved for a while they do it without you, as far as a part can be done that way.
Every number here is ours. Mod only: the places are made from your game; keep them on this machine.
"""
import itertools
import json
import math
import os

H, A_, L, HA, C, F = 'raid1_hellmouth_descent_phase', 'raid1_abyss_maze_phase', 'raid1_lens_bridge_phase', 'raid1_lens_hall_phase', \
    'raid1_lens_council_phase', 'raid1_lens_finale_phase'
WORLD = 'moon_raid_1'
FAR_M = 115.0            # m they shoot over in these rooms
IDLE_M = 3.0             # you have moved when you are this far from where you were
LEAD_S = 14.0            # s you stand about in the Abyss before they go on without you
GO_ON_S = 45.0           # and when they lead you: you may be looking for them, so not before this
AHEAD_M = 10.0           # m the first of them walks before you when they lead
BEHIND_S = 240.0         # and so long before they begin the next part of the raid without you
REST_S = 3.5             # s you get in a lamp's light before they go on
LAMP_M = 6.5             # m of a lamp's light a bot counts on
LAMP_S = 13.0            # s from the first of you at a lamp until they are away from it
SWORD_S = 30.0           # s of game time a sword is in the hand (its own count says what is left: hands.left)
YOURS_S = 4.0            # s a sword is left to you when you are near it
YOURS_M = 16.0
LEFT_S = 5.0             # s a totem may stand empty before the plate is given up
COME_M = 34.0            # m from the plate: there the Swordbearer is shot, not before
COME_S = 32.0            # s he has for the way there; then he is shot where he is
KNEE_S = 6.0             # s Crota stays on his knee
OVER_S = 10.0            # s over his usual time: he does not go any more
STAYS_S = 50.0           # s he stays at one of his places (the bots measure it as they go)
WAIT_END_M = 24.0        # m before the end of the Abyss they wait for you
SHIELD_S = 6.0           # s everybody needs for his shield (until it has been seen)
RUN_MS = 6.3             # m a second somebody with a sword makes
WAIT_M = 10.0            # m from him the one with the sword waits


def d2(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1])


def mid(v):
    return tuple((v[0][k] + v[1][k]) / 2 for k in range(3))


def in_box(p, v, more=0.0):
    return p is not None and all(v[0][k] - more <= p[k] <= v[1][k] + more for k in (0, 1)) and v[0][2] - 2.5 <= p[2] <= v[1][2] + 2.5


class AT:
    """Where the rooms of this raid are. Nothing here is written down in the code: learn() works it out from where the raid's own things stand (places.json,
    your content), and what is so and so many metres from one of them is ours."""
    bridge = gap = crossed = math.inf        # y: the near end of the bridge, the middle of the chasm, from where somebody counts as over there
    window, out, left = (0.0, 0.0, 0.0), (1.0, 0.0), (0.0, 1.0)      # the crystal room's window; which way is out of it (to his throne); and to the left
    floor = 0.0                              # z of the arena before it
    halls, posts, drops = {}, (), ()         # the two halls beside the room; where they stand at the window; the ways down out of it


def learn(obj, vol):
    """Works the places out. -> the names of what is missing (then the parts that need them have no places)."""
    need = [NEAR[0][2], FAR[0][2], 'specops_lens_bridge.o_bridge0', 'barriers.o_window_barrier', 'dark_lens.o_throne_static']
    boxes = ['tv_bridge_crossed', 'tv_left_hall', 'tv_right_hall']
    none = [n for n in need if n not in obj] + [n for n in boxes if n not in vol]
    if none:
        return none
    AT.gap = (obj[need[0]][1] + obj[need[1]][1]) / 2
    AT.bridge, AT.crossed = obj[need[2]][1] - 7.0, vol['tv_bridge_crossed'][0][1]
    w, t = obj[need[3]], obj[need[4]]
    n = max(0.01, d2(w, t))
    AT.window, AT.out, AT.floor = tuple(w), ((t[0] - w[0]) / n, (t[1] - w[1]) / n), t[2]
    AT.halls = {s: (*mid(vol[f'tv_{s}_hall'])[:2], vol[f'tv_{s}_hall'][0][2] + 2.0) for s in ('left', 'right')}
    AT.left = (-AT.out[1], AT.out[0])
    if to_left(AT.halls['left']) < 0.0:
        AT.left = (AT.out[1], -AT.out[0])
    AT.posts = (before(1.9, -7.5), before(1.9, 7.5), before(0.0, -4.0), before(0.0, 4.0), before(-2.0, 0.0))
    AT.drops = tuple((before(5.8, y), before(6.9, y, AT.floor - 1.5)) for y in (0.0, 4.0))
    return []


def before(out, left, z=None):
    """The place so far out of the crystal room's window and so far to the left of its middle (z: at the window's height unless given)."""
    return (AT.window[0] + out * AT.out[0] + left * AT.left[0], AT.window[1] + out * AT.out[1] + left * AT.left[1], AT.window[2] if z is None else z)


def outside(p):
    """Metres out of the window (below 0: in the crystal room)."""
    return (p[0] - AT.window[0]) * AT.out[0] + (p[1] - AT.window[1]) * AT.out[1]


def to_left(p):
    """Metres to the left of the window's middle."""
    return (p[0] - AT.window[0]) * AT.left[0] + (p[1] - AT.window[1]) * AT.left[1]


# ---- you -----------------------------------------------------------------------------------------------------------------------------
def idle(r):
    """Seconds since you last went anywhere (0 while you are down: then somebody comes for you)."""
    k = r.keep.setdefault('idle', {'at': None, 't': r.now})
    if r.you is None or k['at'] is None or math.dist(k['at'], r.you[:3]) > IDLE_M:
        k['at'], k['t'] = (tuple(r.you[:3]) if r.you is not None else None), r.now
    return r.now - k['t']


def pace(r):
    """How fast you go (m/s, over the last second or so)."""
    k = r.keep.setdefault('pace', [])
    if r.you is None:
        k.clear()
        return 0.0
    if not k or r.now > k[-1][0]:
        k.append((r.now, tuple(r.you[:2])))
        while len(k) > 2 and r.now - k[1][0] > 0.9:
            k.pop(0)
    if r.now - k[0][0] < 0.3 or d2(k[0][1], r.you) > 14.0 * (r.now - k[0][0]) + 2.0:
        return 0.0
    return d2(k[0][1], r.you) / (r.now - k[0][0])


def lead_wanted():
    """mod.json "raid_lead": the bots know the way and you follow them (true without it)."""
    try:
        with open(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'mod.json'), encoding='utf-8') as f:
            return json.load(f).get('raid_lead') is not False
    except (OSError, ValueError):
        return True


LEAD = lead_wanted()


def walk_to(r, to):
    """The walk from you to a place, point by point, and how far down it the first of them may stand (asked for at most three times a second)."""
    k = r.mem.setdefault('walk to', {'t': -9.0, 'to': None, 'pts': None})
    if k['pts'] is None or r.now - k['t'] > 0.3 or d2(k['to'], to) > 1.0:
        nav, pts = r.B.NAV, None
        # (you stood where the map knows no floor, the way was asked for from one of them, who was still at the last lamp, and
        # they led you back there. From the floor nearest to you, or from one of them who is beside you; else the last way there was)
        for p in starts(r):
            pts = nav.path(p, to)
            if pts and len(pts) > 1:
                break
        if not pts and k['pts'] is not None and d2(k['to'], to) < 1.0:
            k['t'] = r.now
            return k['pts'], k['safe']
        pts = [tuple(p[:3]) for p in pts] if pts and len(pts) > 1 else [tuple(r.you[:3]), tuple(to[:3])]
        # (the map's way began with three metres back and the same three forth again, so 'ten metres down the way' was beside you, and
        # each waited for the other: a point one can walk past in a straight line is left out)
        while len(pts) > 2 and d2(pts[0], pts[2]) < 16.0 and d2(pts[0], pts[1]) + d2(pts[1], pts[2]) > d2(pts[0], pts[2]) + 1.0 and no_pit(r, pts[0], pts[2]):
            del pts[1]
        # (who follows walks straight at whom he follows, and there are pits: the first of them is never further than there is floor all the way to him)
        # (and further while you run: at 6 to 7 m/s between the lamps they walked to a place ten metres before you that was gone
        # when they got there, and fell behind by 15 to 80 m)
        want = AHEAD_M + 1.6 * max(0.0, pace(r) - 1.5)
        safe = next((m for m in (want, 0.5 * (want + AHEAD_M), AHEAD_M, 8.5, 7.0, 5.5) if no_pit(r, r.you, along(pts, m)[0])), 5.5)
        if d2(along(pts, safe)[0], r.you) < 0.6 * safe:             # (a way that turns back on itself: so far down it that he is before you, not beside you)
            safe = next((safe + m for m in range(1, 11) if d2(along(pts, safe + m)[0], r.you) >= 0.6 * safe and no_pit(r, r.you, along(pts, safe + m)[0])), safe)
        k.update(t=r.now, to=tuple(to[:3]), pts=pts, safe=safe)
    return k['pts'], k['safe']


def starts(r):
    """Where a way of yours may be asked from: you, the floor nearest to you, one of them who stands beside you."""
    nm = getattr(r.B.NAV, 'nm', None)
    if nm is None:
        return []
    got = [r.you]
    for reach in (3.0, 7.0):
        p = r.on_floor(r.you, reach, True)
        if p is not None:
            got.append(p)
    return got + sorted((p for p in r.pose.values() if d2(p, r.you) < 7.0 and abs(p[2] - r.you[2]) < 3.0), key=lambda q: d2(q, r.you))[:2]


def no_pit(r, a, b):
    """Floor on the straight line from a to b, but for cracks of less than two metres."""
    nm = getattr(r.B.NAV, 'nm', None)
    n = max(1, int(d2(a, b) / 0.8))
    return nm is None or all(nm.locate_all(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n, a[2] + (b[2] - a[2]) * k / n, 0.9, 1) for k in range(1, n))


def along(pts, m):
    """The place m metres down a walk (its end when it is shorter), and which way it goes there."""
    for a, b in zip(pts, pts[1:]):
        n = d2(a, b)
        if n > 0.01:
            way = ((b[0] - a[0]) / n, (b[1] - a[1]) / n)
            if n >= m:
                return tuple(a[k] + (b[k] - a[k]) * m / n for k in range(3)), way
            m -= n
    a, b = pts[-2], pts[-1]
    n = max(0.01, d2(a, b))
    return pts[-1], ((b[0] - a[0]) / n, (b[1] - a[1]) / n)


def lead(r, to, why):
    """Who does not know the maze in the dark follows them: two of them walk before you, the first ten metres, the second six, and stand
    still when you do; the others stay at your side."""
    v = pace(r)
    (pts, m1), free = walk_to(r, to), sorted(r.free(), key=lambda b: b.i)
    can = {b.i for b in free}
    g = r.mem['guides'] = [i for i in r.mem.get('guides', []) if i in can]
    # (he stands beside you and you beside him, each waiting for the other, round a corner that hides what comes: then the first goes on, the second stays there)
    k = r.mem.setdefault('beside', {'t': None, 'on': -9.0})
    if g and idle(r) > 1.0 and d2(r.pose[g[0]], r.you) < 6.0:
        k['t'] = k['t'] or r.now
        if r.now - k['t'] > (8.0 if pressed(r, g[0], 9.0) else 1.5):         # (something with claws near by, that nobody gets at: not for ever)
            k['on'] = r.now
    else:
        k['t'] = None
    if r.now - k['on'] < 4.0:
        m1 = AHEAD_M
    first, _ = along(pts, m1)
    while len(g) < min(2, len(can)):
        g.append(min(can - set(g), key=lambda i: d2(r.pose[i], first)))
    for n, i in enumerate(g):
        way_, w_ = along(pts, (m1, min(m1 - 3.5, 5.0 + 0.8 * max(0.0, v - 1.5)))[n])
        at = (way_[0] - 1.6 * n * w_[1], way_[1] + 1.6 * n * w_[0], way_[2])
        # (a point of the way is floor for sure; r.floor would take the biggest piece of floor around, and that may be the one behind you)
        nm = getattr(r.B.NAV, 'nm', None)
        at = at if nm is None or n == 0 or nm.locate_all(at[0], at[1], at[2], 0.3, 1) else way_
        fast = v > 2.5
        r.order(i, 'stand', at=at, r=1.2, why=why, own=True, far=FAR_M, run=fast,
                rush=d2(r.pose[i], at) > (3.0 if fast else 8.0) and not pressed(r, i, 5.0 if fast else 9.0))
    for b in free:
        if b.i not in g:
            r.order(b.i, 'with you', r=4.5, run=v > 2.5)


def dev(r, name):
    o = r.up(name)
    return (o.get('dev') or 0.0) if o else 0.0


def stand(r, i, at, why, rad=1.2, **more):
    r.order(i, 'stand', at=r.floor(at, 5.0) or at, r=rad, why=why, own=True, **{'far': FAR_M, **more})


def guard(r, i, at, why, rad=6.0, reach=90.0, **more):
    """It looks after a place: around it, on the move, whoever comes within reach."""
    r.order(i, 'guard', at=r.floor(at, 5.0) or at, thing=at, r=rad, reach=reach, why=why, own=True, **{'far': FAR_M, **more})


def line(r, i, way, why):
    """Straight from point to point, for where the walking map knows no floor; at the last one it stands."""
    k = r.mem.setdefault('line', {})
    n = k.get((i, why))
    if n is None:                                                   # it may be past the first ones already
        me = r.pose[i]
        n = min(range(len(way)), key=lambda j: d2(me, way[j]))
        if n + 1 < len(way) and d2(me, way[n + 1]) < d2(way[n], way[n + 1]):
            n += 1
    while n < len(way) and d2(r.pose[i], way[n]) < 1.6:
        n += 1
    k[i, why] = n
    if n >= len(way):
        r.order(i, 'stand', at=tuple(way[-1]), r=2.0, why=why, own=True)
    else:
        r.order(i, 'line', way=way, n=n, why=why)


# ---- the sword -----------------------------------------------------------------------------------------------------------------------
def swords(r, squad):
    """The Swordbearer's sword, from the game's own list of what lies there and who carries what (hands.py: look): the one in somebody's hands, else the one
    that lies there longest yet. {'thing', 'at', 't': known since, 'who': None | bot | 0 (you), 'left': s of yours it lasts there or in the hand}; None:
    there is none. (Not the place where he fell: that says nothing of who has it.)"""
    m = r.mem.setdefault('sword', {'red': None, 'n': 0, 'cur': None})
    n = r.squad(squad).get('n') or 0
    if any(True for _ in r.enemies(lambda q: q == squad)):
        m['red'] = True
    elif n == 0 and m['n'] > 0 and m['red']:
        m['red'] = None
        r.say('raid: the Swordbearer is dead')
    m['n'] = n
    H, seen, can = r.hands, m.setdefault('seen', {}), []
    for q in H.swords or ():
        i = q['by']
        if i is not None and (i < 0 or (i, q['thing']) in H.done or i == 0 and r.you is None):
            continue
        if i is None and r.part[0] == L and far_side(q['at']):      # (those over there are for the last stand)
            continue
        if i is None and q['thing'] not in seen:
            r.say(f"raid: his sword lies at {[round(v) for v in q['at']]}" + (f", for {q['left']:.0f} s of game time" if q['left'] else ''))
        t = seen.setdefault(q['thing'], r.now)
        can.append({'thing': q['thing'], 'at': tuple(q['at']), 't': t, 'who': i, 'since': (H.has.get(i) or {}).get('t', r.now) if i is not None else None,
                    'left': (q['left'] if q['left'] is not None else 20.0) / H.speed})
    was = next((c for c in can if m['cur'] and c['thing'] == m['cur']['thing']), None)
    held = [c for c in can if c['who'] is not None]
    if was is not None and (was['who'] is not None or not held and (was['left'] > 8.0 or len(can) == 1)):
        m['cur'] = was
    else:
        m['cur'] = max(held or can, key=lambda c: c['left'], default=None)
    return m['cur']


def yours(r, s):
    """Is the sword left to you? You are near it, and it has not lain there for long; or you would be the last one left on this side."""
    if r.you is None:
        return False
    if r.mem.get('last two'):
        return d2(r.you, s['at']) < 90.0 and r.now - s['t'] < 14.0
    return d2(r.you, s['at']) < YOURS_M and r.now - s['t'] < YOURS_S


def taker(r, s, bots, key='taker'):
    """The bot that takes it: the one that is sent stays sent; the nearest otherwise, and each of them twice at most. None while it is left to you."""
    was = r.mem.get(key)
    if was and was[1] == s['thing'] and was[0] in r.pose and 'sword' in (r.hands.jobs.get(was[0]) or {'what': ''})['what']:
        return was[0]
    if s['who'] is not None or yours(r, s) or not bots:
        return None
    tried = r.mem.setdefault('tried', {})
    can = [i for i in bots if tried.get((i, s['thing']), 0) < 2]
    if not can:
        return None
    i = min(can, key=lambda i: (tried.get((i, s['thing']), 0), r.way(r.pose[i], s['at'])))
    tried[(i, s['thing'])] = tried.get((i, s['thing']), 0) + 1
    r.mem[key] = (i, s['thing'])
    r.hands.take(i, 'sword', s['at'], r.now, SWORD_S, thing=s['thing'])
    r.say(f'raid: bot {i} goes for the sword')
    return i


# ---- 1: the Hellmouth ----------------------------------------------------------------------------------------------------------------
def hellmouth(r):
    """The Hellmouth: everybody on the plate, then down with you."""
    box = r.vol[H + '.tv_raid1_hellmouth_descent']
    at = mid(box)
    if dev(r, H + '.hellmouth_bridge.o_bridge_end') < 0.5:
        bots = sorted(b.i for b in r.free())
        for k, i in enumerate(bots):
            stand(r, i, r.around(at, k, len(bots), 3.2), 'on the plate', eyes=None)
        return
    end = r.obj[H + '.hellmouth_bridge.o_bridge_end']
    since = r.mem.setdefault('bridge', r.now)
    if idle(r) > 45.0 and r.now - since > 45.0:
        # you are not coming: one goes down, and the raid takes everybody along
        i = min((b.i for b in r.free()), default=None)
        if i is not None:
            a = r.obj[H + '.hellmouth_bridge.o_bridge_segment_a']
            line(r, i, [a, end, (end[0] * 0.2, end[1] * 0.2, end[2])], 'goes down')
    for b in r.free():
        r.order(b.i, 'with you', r=5.0) if r.you is not None and not r.off_map(r.you) else stand(r, b.i, r.around(at, b.i, 6, 3.2), 'waits at the bridge')


# ---- 2: the Abyss --------------------------------------------------------------------------------------------------------------------
def route(r):
    """The lamps in the order a party takes them, each with the metres of walking that are left from it. The tool that wrote the places worked it
    out on the walking map (which lamps are worth the way: the dark weighs more with every second out of their light)."""
    got = r.keep.get('route')
    if got is None:
        x = (r.places_.get('extra') or {}).get('route') or {}
        plate = r.obj['finale_sigil.o_sigil_controller']
        end = tuple(x.get('end') or r.floor((plate[0], plate[1] + 6.0, plate[2]), 8.0))
        got = r.keep['route'] = {'lamps': [(tuple(q[:3]), q[3]) for q in x.get('lamps', [])], 'end': end,
                                 'legs': [[tuple(c) for c in g] for g in x.get('legs', [])]}
        r.say(f"raid: the way through the Abyss: {len(got['lamps'])} lamps, {round(got['lamps'][0][1]) if got['lamps'] else '?'} m")
    return got


def pressed(r, i, m=14.0):
    """Something with claws or a blade is close: it is shot first, and nobody turns his back on it."""
    me = r.pose[i]
    return any(math.dist(me[:3], e['pos'][:3]) < m for _, e, _ in r.enemies(lambda n: any(x in n for x in ('thrall', 'exploder', 'dredge'))))


def left_of(way, p, lo=0, hi=99):
    """(metres beside the way, metres of it that are left) for somebody at p, by the legs lo to hi of it (leg k leads to lamp k). (Not the shortest
    walk to the plate over the map: that goes through other rooms than the lamps do, and lamps were left out.)"""
    best = (1e9, None)
    for k, g in enumerate(way['legs']):
        if not lo <= k <= hi:
            continue
        rest = way['lamps'][k][1] if k < len(way['lamps']) else 0.0
        for a, b in zip(reversed(g[:-1]), reversed(g[1:])):         # from the leg's end back
            n = d2(a, b)
            t = max(0.0, min(1.0, ((p[0] - a[0]) * (b[0] - a[0]) + (p[1] - a[1]) * (b[1] - a[1])) / max(1e-6, n * n)))
            off = math.hypot(p[0] - a[0] - t * (b[0] - a[0]), p[1] - a[1] - t * (b[1] - a[1])) + max(0.0, abs(p[2] - a[2] - t * (b[2] - a[2])) - 3.0)
            if off < best[0] - 0.01:
                best = (off, rest + (1.0 - t) * n)
            rest += n
    return best


def ahead(r, way, p):
    """Which lamp of the way comes next for somebody at p (their number: at the plate)."""
    left = left_of(way, p)[1] if way['legs'] else r.way(p, way['end'])
    return next((k for k, (_, m) in enumerate(way['lamps']) if m < left - 4.0), len(way['lamps']))


def abyss(r):
    """The Abyss: from lamp to lamp, then the plate, then over the bridge."""
    way = route(r)
    if not way['lamps']:
        return r.with_you(6.0)
    seg = [dev(r, f'finale_sigil.specops_abyss_bridge.o_bridge_segment[{k}]') for k in range(7)]
    area = r.vol['finale_sigil.specops_abyss_bridge.tv_valid_finale_area']
    if seg[6] > 0.5:
        return out_of_it(r)
    everybody = [p for p in ([r.you] if r.you is not None else []) + list(r.pose.values())]
    lamps = r.mem.setdefault('lamps', {})
    for k, (q, _) in enumerate(way['lamps']):                       # when somebody first came to each
        if k not in lamps and any(d2(p, q) < 9.0 and abs(p[2] - q[2]) < 6.0 for p in everybody):
            lamps[k] = r.now
    if r.you is not None and in_box(r.you, area) or dev(r, 'finale_sigil.o_sigil_controller') > 0.5 or r.mem.get('alone') and r.mem['alone']['k'] >= len(way['lamps']):
        return at_the_plate(r)
    alone = r.mem.get('alone')
    if r.you is not None and idle(r) < 2.0 or r.you is None and alone is None:
        r.mem['alone'] = alone = None                               # you are on your way: with you
    if alone is None:
        if idle(r) > (GO_ON_S if LEAD else LEAD_S) and r.you is not None:
            r.mem['alone'] = alone = {'k': ahead(r, way, r.you), 't': None}
            r.say(f"raid: you stand about: they go on to lamp {alone['k'] + 1}")
        else:
            return through(r, way, lamps) if LEAD and r.you is not None else beside_you(r, way, lamps)
    # by themselves: the next lamp, all together, a moment in its light, and on
    k = alone['k']
    q = way['lamps'][k][0]
    free = r.free()
    for n, b in enumerate(sorted(free, key=lambda b: b.i)):
        stand(r, b.i, r.around(q, n, len(free), 3.0), f'to lamp {k + 1}', 1.5, rush=d2(r.pose[b.i], q) > 12.0 and not pressed(r, b.i))
    there = [i for i, p in r.pose.items() if d2(p, q) < LAMP_M]
    if len(there) >= max(1, len(r.pose) - 1):
        alone['t'] = alone['t'] or r.now
    if alone['t'] and (r.now - alone['t'] > 5.0 or r.now - lamps.get(k, r.now) > LAMP_S):
        r.mem['alone'] = {'k': k + 1, 't': None}


def through(r, way, lamps):
    """They lead you from lamp to lamp: to the next one, some seconds in its light with you, and on before it blows up. One that is about to blow up when you
    get there is passed by."""
    L, k = way['lamps'], r.mem.setdefault('lead', {'k': None, 'lit': None})
    if k['k'] is None:
        near = min(range(len(L)), key=lambda j: d2(L[j][0], r.you))
        k.update(k=near if d2(L[near][0], r.you) < 12.0 else ahead(r, way, r.you), lit=None)
    # (metres of the way you still have before you, by the part of it about the next lamp: you may be further than you were led, you ran past them)
    off, left = left_of(way, r.you, max(0, k['k'] - 1), k['k'] + 2) if way['legs'] else (99.0, None)
    left = left if left is not None and off < 9.0 else 1e9          # (beside the way: that is not 'past it')
    while k['k'] < len(L):
        q = L[k['k']][0]
        d = d2(q, r.you)
        if d < LAMP_M + 0.5:
            k['lit'] = k['lit'] or r.now
        old = r.now - lamps.get(k['k'], r.now)
        if left < L[k['k']][1] - 15.0 and d > 14.0 or old > LAMP_S or k['lit'] and r.now - k['lit'] > REST_S:
            r.say(f"raid: lamp {k['k'] + 1} is done{'' if k['lit'] else ' (not for you: it is about to blow up, or you are past it)'}: on to {'lamp ' + str(k['k'] + 2) if k['k'] + 1 < len(L) else 'the plate'}")
            k.update(k=k['k'] + 1, lit=None)
            continue
        break
    if k['k'] < len(L):
        return lead(r, L[k['k']][0], f"leads you to lamp {k['k'] + 1}")
    return lead(r, way['end'], 'leads you to the plate')


def beside_you(r, way, lamps):
    """You lead: beside you, in the light when there is one near, and out of it before it blows up."""
    if r.you is None:
        return r.with_you(6.0)
    near = min(range(len(way['lamps'])), key=lambda k: d2(way['lamps'][k][0], r.you)) if way['lamps'] else None
    free = sorted(r.free(), key=lambda b: b.i)
    if near is not None and d2(way['lamps'][near][0], r.you) < 11.0 and idle(r) > 0.7:
        q, old = way['lamps'][near][0], r.now - lamps.get(near, r.now)
        for n, b in enumerate(free):
            if old < LAMP_S:
                stand(r, b.i, r.around(q, n, len(free), 3.4), 'in the light', 1.6)
            else:                                                   # it is about to go up: a few steps on, on the way
                nxt = way['lamps'][near + 1][0] if near + 1 < len(way['lamps']) else way['end']
                a = math.atan2(nxt[1] - q[1], nxt[0] - q[0]) + (n - 2) * 0.35
                stand(r, b.i, (q[0] + 13.0 * math.cos(a), q[1] + 13.0 * math.sin(a), q[2]), 'away from the lamp', 2.0)
        return None
    for b in free:
        r.order(b.i, 'with you', r=5.0)
    return None


def at_the_plate(r):
    """The ground before the bridge: one steps on the plate, all stay on that ground."""
    plate = r.obj['finale_sigil.o_sigil_controller']
    lit = dev(r, 'finale_sigil.o_sigil_controller') > 0.5
    free = sorted(r.free(), key=lambda b: d2(r.pose[b.i], plate))
    for n, b in enumerate(free):
        if not lit and n == 0 and not (r.you is not None and d2(r.you, plate) < 9.0 and idle(r) < 6.0):
            stand(r, b.i, plate, 'steps on the plate', 1.0)
        else:
            stand(r, b.i, r.around((plate[0], plate[1] + 7.0, plate[2]), n, len(free), 5.5), 'before the bridge', 4.0)


def out_of_it(r):
    """The bridge stands: everybody runs, over it and down the way out. They stop shortly before its end until you are near (what is behind it takes the
    whole raid along); you are not coming: one of them goes on."""
    gate = r.obj['o_darkness_snare_protection_bridge[0]']
    end = mid(r.vol[A_ + '.tv_phase_complete'])
    stop = (end[0], end[1] + WAIT_END_M, end[2])
    way = [(gate[0], gate[1] - 60.0, gate[2]), stop]                 # (behind the first of them the walking map knows no floor)
    since = r.mem.setdefault('stands', r.now)
    there = [i for i, p in r.pose.items() if d2(p, stop) < 9.0]
    if there:
        r.mem.setdefault('there', r.now)
    you_near = r.you is not None and d2(r.you, end) < 45.0
    go = there and (you_near or r.now - r.mem['there'] > ((40.0 if LEAD else 14.0) if r.you is not None and idle(r) < 6.0 else 5.0))
    # (they lead: nobody goes further than the bridge's end before you are on it)
    come = not LEAD or r.you is None or idle(r) > 30.0 or r.you[1] < gate[1] + 25.0
    if go and r.mem.get('goer') not in there:
        r.mem.setdefault('goer', min(there))
    if r.mem.get('goer') not in r.pose:
        r.mem.pop('goer', None)
    for n, b in enumerate(sorted(r.free(), key=lambda b: b.i)):
        me = r.pose[b.i]
        if b.i == r.mem.get('goer'):
            line(r, b.i, way + [end], 'goes on to the end')
        elif me[1] < gate[1] - 45.0 and come:
            line(r, b.i, [way[0], (stop[0] + (n % 3 - 1) * 1.5, stop[1] + n * 1.2, stop[2])], 'waits before the end')
        else:
            stand(r, b.i, r.around(way[0], n, 5, 2.0), 'over the bridge', 1.5, rush=r.now - since < 40.0)


def abyss_bias(r, b, o, name, e, me, d):
    if o.get('rush') and d > 7.0:
        return None                                                 # on the way from light to light only what is in the way
    if 'shrieker' in name:
        return None if r.hop('ho_invulnerable') and 'finale' in name else 4.0
    if 'ogre' in name:
        return -8.0 + at_you(r, e)
    if 'wizard' in name or 'knights' in name:
        return -5.0 + at_you(r, e)
    return (-3.0 if d < 12.0 else 0.0) + at_you(r, e)


def at_you(r, e, m=7.0):
    """What is upon you counts for more."""
    return -10.0 if r.you is not None and math.dist(r.you[:3], e['pos'][:3]) < m else 0.0


def blade_near(r, i, m=9.0):
    """The nearest of those who fight with a blade, if he is this near: him one keeps away from, whatever one has to hold."""
    me = r.pose[i]
    got = min(((d2(me, e['pos']), e['pos']) for _, e, n in r.enemies(lambda n: any(x in n for x in ('red_knight', 'knights_red', 'blue_knight', 'cleaver')))
               if abs(e['pos'][2] - me[2]) < 5.0), default=(99.0, None))
    return got[1] if got[0] < m else None


def sees_now(r, i, foe):
    """What the game says: does bot i see the enemy at this place? None: it was not asked."""
    b = next((b for b in r.live if b.i == i), None)
    got = min(((math.dist(e['pos'], foe), k) for k, e, _ in r.enemies()), default=(9.0, None))
    v = b.los_seen.get(got[1]) if b is not None and got[0] < 1.5 else None
    return bool(v[0]) if v and r.now - v[1] < 0.5 else None


def blind(r, i, foe, at):
    """(Ir Yut's Wizards, bench: five bots stood where the map promised a view of one and had none, till the song was over): it is there, and for
    2.5 s the game says that it does not see him: not from there again for a while. The places it has given up like that."""
    book = r.mem.setdefault('blind_', {}).setdefault(i, [])
    book[:] = [q for q in book if q[1] > r.now]
    since = r.mem.setdefault('blind_t', {})
    # (the Ogres: all five stood at the foot of a ledge for six minutes, four metres short of a place nobody can walk to: who does not get any
    # further judges the place as if he were there)
    me, legs = r.pose[i], r.mem.setdefault('legs_', {})
    was = legs.get(i)
    if was is None or d2(was[0], me) > 0.7:
        legs[i] = was = (tuple(me[:3]), r.now)
    if at is not None:                                              # (None: whoever asks has no place of his own to judge)
        here, sees = d2(me, at) < 1.8 or r.now - was[1] > 3.0, sees_now(r, i, foe)
        if here and sees is False:
            if r.now - since.setdefault(i, r.now) > 2.5:
                book.append((tuple(at[:3]), r.now + 25.0))
                since.pop(i)
        elif not here or sees:                                      # (not asked just now: that says nothing, the clock goes on)
            since.pop(i, None)
    return [q for q, _ in book]


def sight_spot(r, i, foe, c, reach, lo=13.0, hi=48.0, box=None, avoid=()):
    """Where bot i sees this enemy from, not too near and not too far, with the shortest way: the place it has as long as that is good. None: there is none
    round c."""
    me, k = r.pose[i], r.mem.setdefault('view_', {})
    old = k.get(i)
    if old and r.now - old[1] < 0.8:
        return old[0]
    not_from = blind(r, i, foe, old and old[0])
    # (Crota, bench: two of them on one and the same spot, each in the other's line, and neither fires through a mate: a place of its own for
    # each, and not in front of another's muzzle. Who has the lower number keeps his)
    theirs = [(j, v[0]) for j, v in k.items() if j != i and v[0] and r.now - v[1] < 1.6 and j in r.pose]
    fine = lambda p, more=0.0: lo - more < d2(p, foe) < hi + more and not any(d2(p, q) < 2.5 for q in not_from) and r.seen(foe, p)
    free_ = lambda p, all_=True: not any((all_ or j < i) and in_the_way(p, q, foe) for j, q in theirs)
    if old and old[0] and fine(old[0], 3.0) and d2(old[0], c) <= reach + 1.0 and free_(old[0], False):
        best = old[0]
    elif fine(me) and d2(me, c) <= reach and (box is None or in_box(me, box, -0.8)) and free_(me):
        best = tuple(me[:3])
    else:
        # (the places you shot him from come first, two metres beside you when you are there yourself)
        yours = [p for p in r.yours(foe) if d2(p, c) <= reach + 6.0 and (r.you is None or d2(p, r.you) > 2.5)]
        can = [p for p in [*yours, *(p for _, p in r.spots(c, reach, box is None))]
               if box is None or box[0][0] + 0.8 < p[0] < box[1][0] - 0.8 and box[0][1] + 0.8 < p[1] < box[1][1] - 0.8]
        can.sort(key=lambda p: d2(p, me) + (6.0 if any(d2(p, q) < 3.0 for q in avoid) else 0.0) - (8.0 if p in yours else 0.0))
        best = next((p for p in can if free_(p) and fine(p)), None) or next((p for p in can if fine(p)), None)
    k[i] = (best, r.now)
    return best


def in_the_way(p, q, foe, m=1.1):
    """Two who shoot at the same one: the same spot, or one of them in the other's line."""
    if d2(p, q) < 1.6:
        return True
    if d2(p, q) > 14.0:
        return False
    a, b = (p, q) if d2(p, foe) > d2(q, foe) else (q, p)            # b stands nearer to him: how far from a's line?
    n = max(0.01, d2(a, foe))
    return abs((foe[0] - a[0]) * (b[1] - a[1]) - (foe[1] - a[1]) * (b[0] - a[0])) / n < m


def approach(r, i, foe, lo=12.0):
    """Nobody sees him from where they are: the first place on the way to him from which he is seen (not nearer than lo when there is one, but near if it has
    to be), or a good piece of the way. None: no way there."""
    k = r.mem.setdefault('approach', {})
    old = k.get(i)
    if old and r.now - old[1] < 2.0:
        return old[0]
    not_from = blind(r, i, foe, old and old[0])
    me, nav = r.pose[i], r.B.NAV
    way = nav.path(tuple(me[:3]), r.hands.under(nav.nm, (foe[0], foe[1], foe[2] - 1.0))) if getattr(nav, 'nm', None) is not None else []
    if not way and getattr(nav, 'nm', None) is not None:            # (it stands in the air or on a floor of its own: the nearest place of ours)
        at = r.on_floor(foe, 12.0)
        way = nav.path(tuple(me[:3]), at) if at else []
    best, near, on, last, gone = None, None, None, tuple(me[:3]), 0.0
    for q in way or []:
        n = max(1, int(math.dist(last[:2], q[:2]) / 2.0))
        for j in range(1, n + 1):
            p = tuple(last[a] + (q[a] - last[a]) * j / n for a in range(3))
            gone += math.dist(last[:2], q[:2]) / n
            d = d2(p, foe)
            if gone > 2.0 and d < 55.0 and not any(d2(p, q_) < 2.5 for q_ in not_from) and r.seen(foe, p):      # (over 65 m it is not shot at)
                if d > lo:
                    best = p
                    break
                near = near or (p if d > 4.5 else None)
            # (nothing yet: twelve metres on, or as near as eight metres to him)
            if on is None and (gone >= 12.0 or d < 8.0) and gone > 2.0:
                on = p
        if best is not None:
            break
        last = tuple(q[:3])
    best = best or near or on or (tuple(way[-1][:3]) if way else None)
    k[i] = (best, r.now)
    return best


def hold(r, i, at, box, why, rad, foe=None):
    """It holds a plate or a totem: on its place, or where in the box it sees the one that has to die first, and where a blade comes near in the corner
    of the box that is furthest from him."""
    him, k = blade_near(r, i), r.mem.setdefault('dodge', {})
    if him is not None:
        me = r.pose[i]
        old = k.get(i)
        if old is None or r.now - old[1] > 0.7:
            c = ((box[0][0] + box[1][0]) / 2, (box[0][1] + box[1][1]) / 2, at[2])
            can = [p for _, p in r.spots(c, 9.0, False) if box[0][0] + 0.8 < p[0] < box[1][0] - 0.8 and box[0][1] + 0.8 < p[1] < box[1][1] - 0.8]
            best = max(can, key=lambda p: min(d2(p, him), 9.0) - 0.25 * d2(p, me) - (4.0 if passes(me, p, him) else 0.0), default=None)
            k[i] = old = (best, r.now)
        if old[0]:
            return stand(r, i, old[0], why, 0.8, box=box, dodges=True)
    else:
        k.pop(i, None)
        if foe is not None and not r.sees(foe, r.pose[i]):
            p = sight_spot(r, i, foe, ((box[0][0] + box[1][0]) / 2, (box[0][1] + box[1][1]) / 2, at[2]), 8.0, 6.0, 80.0, box)
            if p:
                return stand(r, i, p, why, 0.8, box=box)
    return stand(r, i, at, why, rad, box=box)


def kite(r, bots, squad, m=11.0, homes=None, blade=None, off=None, to=None):
    """One that only a sword hurts comes at them: they run round him and shoot the others. Who has nothing to hold of these bots. homes: bot -> a place it
    does not go more than HOME_M away from. off: the plate somebody stands on: he is led away from there, and never left so far behind that he turns to
    that one (bench: you ran off the far plate from him, the bridge fell, and with it the one who came with the sword)."""
    squads = (squad,) if isinstance(squad, str) else squad
    for i in bots:
        me = r.pose[i]
        got = min(((d2(me, e['pos']), e['pos']) for _, e, n in r.enemies(lambda n: any(x in n for x in squads)) if abs(e['pos'][2] - me[2]) < 6.0), default=None)
        k = r.mem.setdefault('kite', {})
        if got is None or got[0] > (m + 4.0 if i in k else m):
            k.pop(i, None)
            continue
        him, old = got[1], k.get(i)
        if blade is not None and i != r.mem.get('blade i') and d2(blade, me) < 60.0:
            # somebody comes with the sword: to him and past him, so that the one behind it runs into it (bench: it ran its rounds, and the sword
            # burned down behind the two of them)
            n_ = max(1.0, d2(blade, him))
            at = (blade[0] + 7.0 * (blade[0] - him[0]) / n_, blade[1] + 7.0 * (blade[1] - him[1]) / n_, blade[2])
            v = r.vol.get('tv_bridge_gravity')
            if v and in_box((at[0], at[1], v[0][2]), v, 3.0):       # (two of them ran out on the bridge like that, and that is death without a sword)
                at = (v[0][0] - 6.0 if abs(me[0] - v[0][0]) < abs(me[0] - v[1][0]) else v[1][0] + 6.0, v[1][1] + 4.0, me[2])
            at = r.floor(at, 6.0) or at
            k[i] = (at, r.now)
            r.order(i, 'stand', at=at, r=1.0, why='leads him to the sword', own=True, rush=True)
            continue
        if old is None or r.now - old[1] > 1.2 or d2(old[0], him) < 9.0:
            home = (homes or {}).get(i)
            can = [p for _, p in r.spots(me, 18.0) if d2(p, me) > 4.0]
            best = max(can, key=lambda p: min(d2(p, him), 20.0 if off is None else 14.0) + (0.0 if off is None else 0.3 * min(d2(p, off), 45.0)) - (0.0 if to is None else 0.3 * d2(p, to))
                       - 0.35 * d2(p, me) - (10.0 if passes(me, p, him, 5.0) else 0.0)
                       - (2.0 * max(0.0, d2(p, home) - HOME_M) if home else 0.0), default=None)
            if best is None:
                continue
            k[i] = old = (best, r.now)
        r.order(i, 'stand', at=old[0], r=0.8, why='runs from the Gatekeeper' if 'blue_knight' in squads else 'runs from his blade', own=True, rush=got[0] < 7.0)


def relays(r, relay, bots, yours_):
    """One comes with the sword and this side cannot keep the bridge up all his way: one over there stands ready at the far plate, steps on it when the other
    one has been left, and off again when he is over or before the totems have been awake for ten seconds."""
    _, v, o = FAR[0]
    box, at, who = r.vol[v], r.obj[o], r.pose[relay['who']]
    if 'far plate' in yours_ or not bots:
        return
    him = min((e['pos'] for _, e, _ in r.enemies(lambda n: n.startswith('sq_blue_knight')) if far_side(e['pos'])), key=lambda p: d2(p, at), default=None)
    i = relay.get('far')
    if i not in bots:
        i = relay['far'] = min(bots, key=lambda i: d2(r.pose[i], at) - (min(d2(r.pose[i], him), 25.0) if him else 0.0))
    near_on = any(in_box(q, r.vol[NEAR[0][1]]) for q in [*r.pose.values(), *([r.you] if r.you is not None else [])])
    has = r.hands.holds(relay['who'], r.now)
    if relay['on'] is None and has and not near_on and who[1] < AT.crossed + 3.0:
        relay['on'] = r.now
    if relay['on'] is not None and r.now - relay['on'] < TOTEM_S - 1.1 and who[1] < AT.crossed + 3.0:
        r.order(i, 'stand', at=beside(r, o), r=1.6, why='holds the far plate for the sword', own=True, rush=not in_box(r.pose[i], box))
    else:
        r.order(i, 'stand', at=r.floor((at[0], box[1][1] + 1.8, at[2]), 5.0) or (at[0], box[1][1] + 1.8, at[2]), r=0.7, own=True, rush=in_box(r.pose[i], box),
                why='is over, off the plate' if relay['on'] is not None else 'ready at the far plate')


def draws(r, bots):
    """A Gatekeeper is alive over there and the plate has to be kept: one with nothing to hold goes close to him and leads him to the back, away from the
    plate and both totems, and never so far ahead that he turns to somebody else; the others keep clear of him."""
    him = min(((d2(e['pos'], r.pose[i]), e['pos'], i) for _, e, n in r.enemies(lambda n: n.startswith('sq_blue_knight')) if far_side(e['pos']) for i in bots),
              default=None, key=lambda q: q[0] - (6.0 if q[2] == r.mem.get('drawer') else 0.0))
    if him is None:
        return
    d, at, i = him
    r.mem['drawer'] = i
    plate = r.obj[FAR[0][2]]
    back = (plate[0], plate[1] + 42.0, plate[2])
    if d > 9.0:
        n = max(1.0, d2(back, at))
        to = tuple(at[k] + (back[k] - at[k]) / n * 7.0 for k in (0, 1)) + (at[2],)
        r.order(i, 'stand', at=r.floor(to, 6.0) or to, r=1.0, why='draws the Gatekeeper away', own=True, rush=True)
    else:
        kite(r, [i], 'blue_knight', homes={i: back}, off=plate)
    kite(r, [j for j in bots if j != i], 'blue_knight', off=plate)


def passes(a, b, p, m=3.5):
    """Does the way from a to b lead past p?"""
    n = d2(a, b)
    t = max(0.0, min(1.0, ((p[0] - a[0]) * (b[0] - a[0]) + (p[1] - a[1]) * (b[1] - a[1])) / (n * n))) if n > 0.1 else 0.0
    return d2((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t), p) < m


# ---- 3: the bridge -------------------------------------------------------------------------------------------------------------------
NEAR = (('plate', 'specops_lens_sigil.tv_sigil', 'specops_lens_sigil.o_sigil_platform'), ('left totem', 'specops_bridge_sentinel_1.tv_sentinel', 'specops_bridge_sentinel_1.o_sentinel'),
        ('right totem', 'specops_bridge_sentinel_2.tv_sentinel', 'specops_bridge_sentinel_2.o_sentinel'))
FAR = (('far plate', 'specops_lens_sigil_far.tv_sigil', 'specops_lens_sigil_far.o_sigil_platform_far'), ('far left totem', 'specops_bridge_sentinel_3.tv_sentinel', 'specops_bridge_sentinel_3.o_sentinel'),
       ('far right totem', 'specops_bridge_sentinel_4.tv_sentinel', 'specops_bridge_sentinel_4.o_sentinel'))
TOTEM_S = 9.0            # s a totem may be alone (it kills after ten)
HOME_M = 16.0            # m round its totem somebody runs from a Gatekeeper


def far_side(p):
    return p is not None and p[1] > AT.gap


def apart(r, a, b):
    """The chasm is between these two: nobody goes over without a sword, not even for you."""
    return r.part is not None and r.part[0] == L and far_side(a) != far_side(b)


def beside(r, name, me=None):
    """Where a bot stands at a plate or a totem: on the plate; at a totem a step beside it, away from the chasm."""
    at = r.obj[name]
    if 'sentinel' in name:
        back = -1.0 if at[1] < AT.gap else 1.0
        at = (at[0], at[1] + 3.0 * back, at[2])
    return r.floor(at, 7.0) or at


def your_posts(r):
    """The plate or totem you have taken: once you have stood in it for a second and a half, and until you have been out of it for three (who runs from a
    Gatekeeper comes back) or stand in another one."""
    k = r.mem.setdefault('your posts', {'at': None, 'since': r.now, 'yours': None, 'out': r.now})
    at = next((n for n, box, _ in NEAR + FAR if r.you is not None and in_box(r.you, r.vol[box], -1.0)), None)
    if at != k['at']:
        k.update(at=at, since=r.now)
    if at is not None and r.now - k['since'] >= 1.5:
        k['yours'] = at
    if k['yours'] is not None and at == k['yours']:
        k['out'] = r.now
    elif r.now - k['out'] > 3.0 or r.you is not None and far_side(r.you) != k['yours'].startswith('far') if k['yours'] else False:
        k['yours'] = None
    return {k['yours']} if k['yours'] else set()


def pair(r, key, posts, only):
    """posts: [(name, place)]: which of these bots goes to which, so that the last of them is there soonest (ten seconds alone, and a totem kills). Who stands at
    one already keeps it. {bot: name}"""
    had = r.mem.setdefault('pair', {}).get(key, {})
    free = [b.i for b in r.free() if b.i in only]
    out = {i: n for i, n in had.items() if i in free and any(q[0] == n for q in posts) and d2(r.pose[i], next(q[1] for q in posts if q[0] == n)) < 9.0}
    left, rest = [q for q in posts if q[0] not in out.values()], [i for i in free if i not in out]
    if left and rest:
        n = min(len(left), len(rest))
        cost = lambda m: (max(c for *_, c in m), sum(c for *_, c in m))
        best = min(([(i, q[0], r.way(r.pose[i], q[1]) - (4.0 if had.get(i) == q[0] else 0.0)) for i, q in zip(who, what)]
                    for what in itertools.combinations(left, n) for who in itertools.permutations(rest, n)), key=cost)
        out.update({i: name for i, name, _ in best})
    r.mem['pair'][key] = dict(out)
    return out


def attended(r, key, inside):
    """(bench) he ran through the totem's ground with the Gatekeeper behind him, three tenths of a second, the script looks twice a second, and
    everybody was dead. A visit counts once it has lasted."""
    k = r.mem.setdefault('inside', {})
    if not inside:
        k.pop(key, None)
        return False
    return r.now - k.setdefault(key, r.now) > 0.9


def around_it(r, i, name):
    """A Gatekeeper is upon the one at this totem: it leads him round outside and is back before the totem has been alone for too long. In fourteen metres of
    box nobody gets away from him. True when it runs."""
    _, v, o = post_of(name)
    me, seen = r.pose[i], r.mem.setdefault('touched', {})
    if attended(r, (i, name), in_box(me, r.vol[v], -0.5)):
        seen[name] = r.now
    if name not in seen or 'plate' in name or r.now - seen[name] + d2(me, r.obj[o]) / RUN_MS > TOTEM_S - 2.4 or (i, name) in r.mem['inside'] and seen[name] != r.now:
        return False                                                # (back to it, whoever stands there, and there long enough to count)
    blades = ('blue_knight',) if name.startswith('far') else ('red_knight', 'cleaver')
    him = min(((d2(me, e['pos']), e['pos']) for _, e, n in r.enemies(lambda n: any(x in n for x in blades)) if abs(e['pos'][2] - me[2]) < 6.0), default=(99.0, None))
    if him[0] > 8.0:
        return False
    if name.startswith('far'):
        kite(r, [i], blades, homes={i: r.obj[o]}, off=r.obj[FAR[0][2]])
    else:                                                           # (his sword is wanted near the bridge: that way)
        kite(r, [i], blades, homes={i: r.obj[o]}, to=r.obj[NEAR[0][2]])
    return i in r.new


def post_of(name):
    return next(q for q in NEAR + FAR if q[0] == name)


def off_the_plate(r, side):
    """A plate wakes its totems, and a totem nobody stands at for ten seconds kills everybody. So nobody steps on the plate before both have somebody,
    and off it again when one has been left for a while: the bridge is lost then, and nothing else."""
    all_ = [*r.pose.values(), *([r.you] if r.you is not None else [])]
    empty, there = r.mem.setdefault('empty', {}), set()
    for n, box, _ in side[1:]:
        inside = any(in_box(p, r.vol[box], -0.3) for p in all_)
        if inside:
            there.add(n)
        if attended(r, ('any', n), inside):
            empty.pop(n, None)
        else:
            empty.setdefault(n, r.now)
    left = [n for n, _, _ in side[1:] if n in empty]
    if any(in_box(p, r.vol[side[0][1]]) for p in all_):
        # (who leads a blade round outside is back in time: the bridge is not given up for that. One that is late, or dead, is not waited for. Off the plate
        # takes a second, and the script looks twice a second)
        own = {n: i for i, n in (r.mem.get('near' if side is NEAR else 'homes') or {}).items()}

        def lost(n):
            t, i = r.now - empty[n], own.get(n)
            if n in there:
                return t > TOTEM_S - 0.4
            if (r.mem.get('relay') or {}).get('post') == n:         # (left for the sword: eight seconds are his)
                return t > TOTEM_S - 1.1
            return t > LEFT_S if i not in r.pose else t + max(0.0, d2(r.pose[i], r.obj[post_of(n)[2]]) - 3.0) / RUN_MS > TOTEM_S - 1.2
        return any(lost(n) for n in left)
    return bool(left)


def bridge(r):
    """The bridge: plate and totems, the Swordbearer, over with his sword, the Gatekeeper."""
    pose = r.pose
    v = r.vol['tv_bridge_gravity']
    r.shun = [(v[0][:2], (v[1][0], v[1][1] + 2.0))]                  # nobody waits or hides on the bridge itself, nor on a plate: it would answer
    for name in (NEAR[0][1], FAR[0][1]):
        v = r.vol[name]
        r.shun.append(((v[0][0] - 1.5, v[0][1] - 1.5), (v[1][0] + 1.5, v[1][1] + 1.5)))
    near = sorted(i for i, p in pose.items() if not far_side(p))
    far = sorted(i for i, p in pose.items() if far_side(p))
    you_near = r.you is not None and not far_side(r.you)
    you_far = far_side(r.you)
    stands = all(dev(r, f'specops_lens_bridge.o_bridge{k}') > 0.5 for k in range(7))
    s = swords(r, 'sq_red_knight')
    holder = s['who'] if s else None
    down = (r.B.YOU_DOWN or {}).get('pos') if r.you is None else None
    if holder and far_side(pose.get(holder)) and down and far_side(down) and not any(far_side(e['pos']) for _, e, _ in r.enemies(lambda n: n.startswith('sq_blue_knight'))):
        # (bench: you lay there for thirty seconds, the only one on that side ran about with what was left of his sword, and the party was dead)
        r.say(f'raid: the Gatekeeper is dead and you are down: bot {holder} is done with the sword')
        r.hands.drop(holder)
        r.hands.leave(holder)
        s = holder = r.mem['sword']['cur'] = None
    yours_ = your_posts(r) if holder != 0 else set()                # (you have the sword: your place is free at once)
    if holder != 0 and r.you is not None:                           # (a plate wakes its totems with your first step on it: no waiting there)
        yours_ |= {side[0][0] for side in (NEAR, FAR) if in_box(r.you, r.vol[side[0][1]])}
    done = not near and not you_near and (far or you_far)
    if you_far and near and (dev(r, L + '.no_exit_door') > 0.5 or r.alive('sq_boss_left') or r.alive('sq_boss_right')):
        # the script is done with the bridge and somebody is still on this side: nothing brings him over, so he is fetched
        for i in near:
            r.hands.drop(i)
            r.hands.leave(i)
            r.order(i, 'with you', r=6.0, put=r.you)
        near, done = [], True
    if done:
        him = [e['pos'] for _, e, n in r.enemies(lambda n: n.startswith('sq_blue_knight') or 'final_blue' in n) if far_side(e['pos'])]
        return None if him and last_one(r, him) else after_it(r, far)
    # who is over there holds that side once three can: then nobody has to be left behind
    crew = len([i for i in far if i != holder]) + len([n for n in yours_ if n.startswith('far')])
    trio = crew >= 3 and (near or you_near)
    # (bench, you on this side's plate: a Gatekeeper was left over there, the three kept their places for nobody and he killed one of them every
    # half minute, so nothing stood when the sword came. With him alive they only take their places when it counts: the Swordbearer is here, his sword lies
    # or is on its way, or this side has not three left)
    him_there = any(far_side(e['pos']) for _, e, _ in r.enemies(lambda n: n.startswith('sq_blue_knight')))
    if him_there and s is None and not any(True for _ in r.enemies(lambda n: n == 'sq_red_knight')) and len(near) + bool(you_near) >= 3:
        trio = False
    # (bench: with every step a Gatekeeper drove one of those three off his totem this side was let go or taken again, every 15 s, and the bridge,
    # which takes 21 s, never stood: this side is let go when all three places over there have been kept for four seconds, and taken again when one of
    # them has been empty for eight)
    k = r.mem.setdefault('far side', {'on': False, 'since': None, 'last': -99.0})
    touched, both = r.mem.get('touched') or {}, [*pose.values(), *([r.you] if r.you is not None else [])]
    if trio and all(any(in_box(q, r.vol[v], 0.6) for q in both) or n != 'far plate' and r.now - touched.get(n, -99.0) < 7.0 for n, v, _ in FAR):
        k['since'], k['last'] = k['since'] if k['since'] is not None else r.now, r.now
    elif r.now - k['last'] > 2.5:
        k['since'] = None
    # (and while a Gatekeeper is alive over there only when there are not three left to hold this one: for a sword there is the relay, further down)
    let = not him_there or len(near) + bool(you_near) < 3
    relay = r.mem.get('relay')
    if relay and (s is None or s['t'] != relay['t'] or relay['who'] not in pose):
        relay = r.mem['relay'] = None
    # (bench: you stood on this side's plate, the three over there had theirs, the two here let go of their totems and came to you, and ten seconds
    # later everybody was dead. While you stand on it two of them stay at its totems, whatever is held over there)
    yours_awake = r.you is not None and (in_box(r.you, r.vol[NEAR[0][1]], 0.5) or 'plate' in yours_) and len(near) >= 2
    let = let and not relay and not yours_awake
    if not let or r.now - k['last'] > 8.0 or not (near or you_near):
        k['on'] = False
    elif not k['on'] and trio and k['since'] is not None and r.now - k['since'] > 4.0:
        k['on'] = True
        r.say('raid: all three places over there are kept: this side is let go')
    from_far = k['on']
    trio = trio or from_far
    # the far plate answers to three over there, and the one with the sword counts as well: with somebody on it both totems are awake, and one of them left
    # alone for ten seconds is everybody's death
    heads = [q for q in [*pose.values(), *([r.you] if r.you is not None else [])] if q[1] > AT.crossed]
    awake = not trio and len(heads) >= 3 and any(in_box(q, r.vol[FAR[0][1]]) for q in heads)
    busy = {i for i in pose if r.hands.holds(i, r.now)}
    r.mem['last two'] = you_near and len(near) == 1
    if s and s['who'] is None and near:
        spare = [i for i in near if i not in busy and (from_far or i not in set((r.mem.get('near') or {}).keys()))]
        # (bench: he had it eighteen seconds in his hand till the bridge stood again, and ten were not enough for the Gatekeeper: he waits beside it,
        # and takes it when the bridge is nearly there, or when it will not lie there much longer)
        if spare and sum(dev(r, f'specops_lens_bridge.o_bridge{k}') > 0.5 for k in range(7)) < 5 and s['left'] > 14.0 and not yours(r, s) \
                and not any('sword' in (r.hands.jobs.get(i) or {'what': ''})['what'] for i in spare):
            i = min(spare, key=lambda i: r.way(pose[i], s['at']))
            # (five metres from it: right beside it Square is the sword's, and it cannot reload)
            stand(r, i, (s['at'][0] + 3.5, s['at'][1] + 3.5, s['at'][2]), 'waits beside the sword for the bridge', 1.0)
        else:
            t = taker(r, s, spare or [])
            if t is not None:
                busy.add(t)
        # (bench: the sword lay there, all three of this side held the bridge for it, and nobody took it, or this side was let go for it and the bridge
        # fell under him. A totem kills after ten seconds, not at once: one goes with the sword, the plate is kept until his totem has been alone for eight,
        # and from then on somebody over there keeps theirs for as long as the way over takes)
        if relay is None and not spare and not from_far and len(heads) >= 3 and stands and not yours(r, s):
            keeps = {i: n for i, n in (r.mem.get('near') or {}).items() if i in near and i not in busy}
            can = [i for i, n in keeps.items() if n != 'plate']
            if can and 'plate' in keeps.values():                   # (not from a totem of the plate you stand on: you would not know that you have to leave it)
                i = min(can, key=lambda i: r.way(pose[i], s['at']))
                t = taker(r, s, [i])
                if t is not None:
                    relay = r.mem['relay'] = {'who': t, 't': s['t'], 'post': keeps[t], 'on': None}
                    busy.add(t)
                    r.say(f"raid: bot {t} leaves the {keeps[t]} for the sword; the plate is kept, then theirs over there")
    for i in busy:
        r.order(i, 'sword', why='has the sword' if r.hands.holds(i, r.now) else 'takes the sword')
    red = next((e['pos'] for _, e, n in r.enemies(lambda n: n == 'sq_red_knight')), None)
    # his sword burns down in the hand, and over the bridge and back to him it is sixty metres: he is let come before anybody shoots him
    if red is None:
        r.mem.pop('red_t', None)
    came = r.mem.setdefault('red_t', r.now) if red is not None else r.now
    r.mem['red'] = red is not None and (d2(red, r.obj[NEAR[0][2]]) < COME_M or r.now - came > COME_S
                                        or any(d2(red, q) < 13.0 for q in [*pose.values(), *([r.you] if r.you is not None else [])]))
    if red is not None and not r.mem['red']:
        red = None
    # (bench: the sword was over there after seventeen of its thirty seconds, and the Gatekeeper forty-five metres further on, behind one of us: from
    # the moment somebody has it they lead him to the bridge's end, where it arrives)
    coming = him_there and holder is not None and holder not in far and not (holder == 0 and you_far)
    if relay:
        relays(r, relay, [i for i in far if i not in busy], yours_)
    if not awake and not trio:                                      # (nothing over there hangs on them yet: they keep away from him)
        homes = r.mem.setdefault('homes', {})
        # (never far from the plate: one ran a hundred metres from him, and when both totems woke he was not there)
        hub = (r.obj[FAR[0][2]][0], r.obj[FAR[0][2]][1] + (28.0 if relay else 12.0), r.obj[FAR[0][2]][2])
        blade = r.you if holder == 0 else pose.get(holder) if holder else None
        kite(r, [i for i in far if i not in busy and i not in r.new], 'blue_knight', homes={i: r.obj[post_of(homes[i])[2]] if i in homes and not coming else hub for i in far},
             blade=blade if blade is not None and blade[1] > AT.crossed - 8.0 else None)
    slots = [(n, r.obj[o], 0 if n in yours_ else 1) for n, _, o in NEAR if not relay or n != relay['post']] if not from_far else []
    got = r.share(slots, 'near', only=[i for i in near if i not in busy])
    r.mem['near'] = got
    wait = off_the_plate(r, NEAR) if not from_far else False
    for i, n in got.items():
        if n == 'plate' and wait:
            r.order(i, 'stand', at=beside_plate(r, NEAR, pose[i]), r=0.8, why='waits for the totems', own=True, rush=True)
            continue
        if around_it(r, i, n):
            continue
        hold(r, i, beside(r, next(o for m, _, o in NEAR if m == n)), r.vol[next(v for m, v, _ in NEAR if m == n)], 'holds the ' + n, 1.6 if n == 'plate' else 2.2, red)
    # a sword lies near you and you hold something: somebody stands ready beside you, so that the bridge does not go while you take it (bench: it had
    # to grow again, and your sword was gone before you were at him)
    if s and s['who'] is None and not from_far and r.you is not None and d2(r.you, s['at']) < 20.0:
        n = next((n for n in yours_ if n in {q[0] for q in NEAR}), None)
        rest = [b.i for b in r.free() if b.i in near]
        if n and rest:
            _, v, o = post_of(n)
            hold(r, min(rest, key=lambda i: d2(pose[i], r.obj[o])), beside(r, o), r.vol[v], 'takes over the ' + n, 2.2, red)
    # over there: all three places once three can. Two of us and you: its totems, the plate is yours, and nobody on this side has to stay behind. And when
    # it is awake already whoever is there goes to a totem, the one with the sword if there is nobody else
    idle_far = [i for i in far if i not in busy and not (relay and relay.get('far') == i)]
    want = [q for q in FAR if q[0] not in yours_] if trio else [q for q in FAR[1:] if q[0] not in yours_] if awake or you_far and len(idle_far) >= 2 and not coming else []
    if want:
        homes = r.mem.setdefault('homes', {})                       # (who runs from him just now keeps his totem all the same)
        for i in [i for i, n in homes.items() if i not in idle_far or n not in {q[0] for q in want}]:
            homes.pop(i)
        away = {n for i, n in homes.items() if i in r.new}
        got = pair(r, 'far', [(n, r.obj[o]) for n, _, o in want if n not in away], idle_far)
        homes.update(got)
        wait = trio and off_the_plate(r, FAR)
        over_it = any(AT.bridge < q[1] < AT.crossed + 3.0 for q in both)      # somebody is on the bridge
        for i, n in got.items():
            _, v, o = post_of(n)
            if n == 'far plate' and (wait and blade_near(r, i) or not over_it and blade_near(r, i, 6.0)):
                # (he comes at the one on the plate: that one leads him round and is back, dead he holds nothing. But for somebody on the bridge he stays)
                kite(r, [i], 'blue_knight', homes={i: r.obj[o]})
                if i in r.new:
                    continue
            if n == 'far plate' and wait:
                r.order(i, 'stand', at=beside_plate(r, FAR, pose[i]), r=0.8, why='waits for the totems', own=True, rush=True)
            elif not around_it(r, i, n):
                hold(r, i, beside(r, o), r.vol[v], 'holds the ' + n + ('' if trio else ' for you'), 1.6 if n == 'far plate' else 2.2)
        if awake or trio:                                           # (whoever has nothing to hold over there draws him away from those who have)
            rest = [i for i in idle_far if i not in got and i not in r.new]
            if rest and him_there:
                draws(r, rest)
            else:
                kite(r, rest, 'blue_knight')
    r.mem['blade post'] = None
    if awake and holder in far:
        # (his totem is chosen once: with every step of the other one to the side he turned round, and came too late for either)
        k = r.mem.setdefault('blade duty', {})
        if k.get('who') != holder or k.get('t') != s['t'] or k['at'] in yours_:
            k.clear()
            k.update(who=holder, t=s['t'], at=next((q[0] for q in FAR[1:] if q[0] not in got.values() and q[0] not in yours_), None))
        if k['at'] and not any(in_box(pose[i], r.vol[post_of(k['at'])[1]]) for i in idle_far):
            r.mem['blade post'] = (post_of(k['at'])[2], post_of(k['at'])[1])
    # (somebody fell and one place was empty: the bridge went from under the one with the sword. Nobody steps on it before every place is taken)
    side_ = FAR if from_far else NEAR
    # (bench: and who leads a Gatekeeper round outside has his place all the same: one stood at the edge till his sword was gone, four times over)
    # (a relay: theirs answers only to three over there; with fewer the bridge would go from under him)
    r.mem['places'] = bool(relay and len(heads) >= 3 and any(in_box(q, r.vol[p[0][1]]) for q in both for p in (NEAR, FAR))) or not relay and all(q[0] in yours_ or any(in_box(p, r.vol[q[1]], 1.0) for i, p in pose.items() if i not in busy)
                          or 'plate' not in q[0] and r.now - (r.mem.get('touched') or {}).get(q[0], -99.0) < 6.0 for q in side_)
    # the others: ready for the Swordbearer behind the plate on this side, around the far plate on that one
    mine, theirs = r.obj[NEAR[0][2]], r.obj[FAR[0][2]]
    ours = [p for i, p in pose.items() if p[1] > AT.gap - 20.0] + ([r.you] if r.you is not None and r.you[1] > AT.gap - 20.0 else [])
    grown = sum(dev(r, f'specops_lens_bridge.o_bridge{k}') > 0.5 for k in range(7))
    over = min(((min(d2(q, e['pos']) for q in ours), e['pos']) for _, e, n in r.enemies(lambda n: 'blue' not in n and 'boss' not in n)
                if far_side(e['pos'])), default=(99.0, None)) if ours and (grown < 6 or holder) else (99.0, None)
    over = over[1] if over[0] < 45.0 else None
    left_ = [p for p in pose.values() if not far_side(p)] + ([r.you] if you_near else [])
    back = min(((min(d2(q, e['pos']) for q in left_), e['pos']) for _, e, n in r.enemies(lambda n: 'blue' not in n) if not far_side(e['pos'])),
               default=(99.0, None)) if left_ and from_far else (99.0, None)
    back = back[1] if back[0] < 30.0 else None
    for n, b in enumerate(sorted(r.free(), key=lambda b: b.i)):
        if far_side(pose[b.i]):
            if back is not None:                                    # somebody is left over there: they shoot from the edge what is after him
                spot = sight_spot(r, b.i, back, theirs, 20.0, 30.0, 112.0, avoid=[p for i, p in pose.items() if i != b.i])
                if spot is not None:
                    stand(r, b.i, spot, 'shoots over the chasm', 0.9, reach=115.0)
                    continue
            if coming:
                guard(r, b.i, (theirs[0] + (-9.0, 9.0, 0.0)[n % 3], theirs[1] + 12.0, theirs[2]), 'waits for the sword at the bridge', 4.0, 45.0)
                continue
            guard(r, b.i, nest(r, 'over there', theirs, 24.0, 'obj_farside', n, (FAR[0][1],)), 'stays alive over there', 3.0, 45.0)
        elif holder == 0 or (s and yours(r, s)):
            guard(r, b.i, (mine[0] + (-12.0, 12.0, 0.0)[n % 3], mine[1] - (6.0, 6.0, 18.0)[n % 3], mine[2]), 'covers you', 4.0, 110.0)
        else:
            spot = sight_spot(r, b.i, red, pose[b.i], 20.0, avoid=[p for i, p in pose.items() if i != b.i]) if red is not None else None
            if spot is not None:
                stand(r, b.i, spot, 'hunts the Swordbearer', 0.9, burst=True)
                continue
            if red is None and over is not None:                    # he is not here yet: help the ones over there from the edge
                spot = sight_spot(r, b.i, over, mine, 18.0, 30.0, 105.0, avoid=[p for i, p in pose.items() if i != b.i])
                if spot is not None:
                    stand(r, b.i, spot, 'shoots over the chasm', 0.9, reach=115.0)
                    continue
            if from_far and you_near and red is None:                # nothing has to be held on this side any more: together
                r.order(b.i, 'with you', r=6.0)
                continue
            spot = ambush(r, n)
            guard(r, b.i, spot, 'waits for the Swordbearer', 5.0, 110.0, burst=bool(r.mem['red']), save=not r.mem['red'])
    step_off(r, ({'far plate'} if relay else set()) | {n for n in (r.mem['near'] or {}).values()} | (set((r.mem.get('homes') or {}).values()) if trio else set()) | yours_)


def beside_plate(r, side, p):
    """The nearest place beside this side's plate, never towards the chasm."""
    box, away = r.vol[side[0][1]], -1.0 if side is NEAR else 1.0
    outs = [(box[0][0] - 2.0, p[1], p[2]), (box[1][0] + 2.0, p[1], p[2]), (p[0], (box[0][1] if side is NEAR else box[1][1]) + 2.0 * away, p[2])]
    return r.floor(min(outs, key=lambda q: d2(q, p)), 5.0) or outs[2]


def step_off(r, held):
    """(bench) one of them waited for the Swordbearer on the edge of the plate, the totems woke, nobody was at them, and ten seconds later everybody was
    dead. Whoever has been on a plate for a second and a half that nobody is to hold now gets off it, whatever else he is doing."""
    on = r.mem.setdefault('on plate', {})
    for side in (NEAR, FAR):
        name, v, o = side[0]
        box = r.vol[v]
        for i, p in r.pose.items():
            if name in held or not in_box(p, box, 0.6) or (r.new.get(i) or {}).get('job') == 'sword':
                on.pop((name, i), None)
                continue
            there = r.now - on.setdefault((name, i), r.now)
            if there < 1.5 or there < 6.0 and any(b.i == i and b.revive_job() for b in r.live):      # (who picks somebody up there may finish it)
                continue
            r.order(i, 'stand', at=beside_plate(r, side, p), r=0.8, why='steps off the plate', own=True, rush=True)


def comes_back(r, i, you):
    """Where one that fell gets up again: on the side it fell on. (Beside you, it was over the chasm without a sword; and the side it had to hold was one short.)"""
    fell = r.lasts.get(i)
    if r.part[0] != L or you is None or not fell or far_side(fell) == far_side(you):
        return you
    if not any(far_side(p) == far_side(fell) for p in r.pose.values()):
        return you                                                  # (the last one over there: no Swordbearer comes for him any more)
    side = FAR if far_side(fell) else NEAR
    at = r.obj[side[0][2]]
    return r.floor((at[0] + 2.0 * (i - 3), at[1] + (13.0 if side is FAR else -13.0), at[2]), 8.0)


def ambush(r, n):
    """Where the ones with nothing to hold wait for the Swordbearer: beside the plate, in sight of the way he comes (his sword is wanted there, not at the
    top of his stairs)."""
    got = r.keep.get('ambush')
    if got is None:
        mine, him = r.obj[NEAR[0][2]], spawn(r, 'sq_red_knight') or r.obj[NEAR[1][2]]
        # (bench: he went for whoever stood nearest to his stairs, the one at the left totem, and more than half of his swords lay over there.
        # They stand further out than that one: he comes down the middle to them)
        c = tuple(mine[k] + (him[k] - mine[k]) * 0.22 for k in range(3))
        way = [tuple(mine[k] + (him[k] - mine[k]) * f for k in range(3)) for f in (0.35, 0.5, 0.65)]
        can = [(p, d2(p, mine)) for _, p in r.spots(c, 18.0)]
        can = [(p, d) for p, d in can if 5.0 < d < 26.0 and not in_box(p, r.vol[NEAR[0][1]], 5.5) and sum(r.sees(q, p) for q in way) >= 2] or [(c, 18.0)]
        got = []
        for _ in range(3):
            best = min(can, key=lambda q: abs(q[1] - 20.0) - 3.0 * sum(r.sees(w, q[0]) for w in way) - (0.0 if all(d2(q[0], o) > 6.0 for o in got) else -40.0))
            got.append(best[0])
        r.keep['ambush'] = got
        r.say(f"raid: they wait for the Swordbearer at {[tuple(round(v) for v in p) for p in got]}")
    return got[n % len(got)]


def nest(r, name, at, reach, objective, n=0, off=()):
    """The places round a spot that the fewest can see who come there: from where they come and where they stand to shoot (your game files), past the
    rocks of the walking map. For who has to stay alive there on his own."""
    got = r.keep.get('nest ' + name)
    if got is None:
        x = r.places_.get('extra') or {}
        eyes = [tuple(p) for k, v in (x.get('stands') or {}).items() if k.endswith('/' + objective) for p in v]
        eyes += [tuple(p) for k, p in (x.get('spawns') or {}).items() if d2(p, at) < 110.0 and far_side(p) == far_side(at)]
        can = sorted((sum(r.sees(e, p) for e in eyes) + 0.15 * d2(p, at), p) for _, p in r.spots(at, reach)
                     if not any(in_box(p, r.vol[v], 2.0) for v in off))      # (off: not on a plate: it would answer, and its totems with it)
        got = []
        for c, p in can:
            if all(d2(p, q) > 3.5 for q in got):
                got.append(p)
            if len(got) == 3:
                break
        got = got or [tuple(at)]
        r.keep['nest ' + name] = got
        r.say(f"raid: {name}: hidden from most of {len(eyes)}: {[tuple(round(v) for v in p) for p in got]}")
    return got[n % len(got)]


def spawn(r, squad):
    """Where a squad of this raid comes from (from your game files), or None."""
    s = (r.places_.get('extra') or {}).get('spawns') or {}
    return next((tuple(p) for n, p in s.items() if n.endswith('/' + squad)), None)


def last_one(r, him):
    """Everybody is over, and a Gatekeeper outlived the last sword: the swords that lie over there are for him. One takes the nearest, the others keep away
    from him and hold up what comes besides."""
    lie = [q for q in r.hands.swords or () if q['by'] is None and far_side(q['at'])]
    blades = [i for i in r.pose if r.hands.holds(i, r.now)]
    you = r.you is not None and any(d2(r.you, q['at']) < 7.0 for q in lie) and r.now - r.mem.setdefault('lie_t', r.now) < YOURS_S + 3.0
    if lie and not blades and not you:
        was = r.mem.get('last taker')
        i = was if was in r.pose and 'sword' in (r.hands.jobs.get(was) or {'what': ''})['what'] else None
        if i is None:
            q = min(lie, key=lambda q: min((r.way(p, q['at']) for p in r.pose.values()), default=0.0))
            can = [i for i in r.pose if r.mem.setdefault('tried last', {}).get(i, 0) < 3] or list(r.pose)
            if can:
                i = min(can, key=lambda i: r.way(r.pose[i], q['at']))
                r.mem['tried last'][i] = r.mem['tried last'].get(i, 0) + 1
                r.mem['last taker'] = i
                r.hands.take(i, 'sword', q['at'], r.now, SWORD_S, thing=q['thing'])
                r.say(f'raid: a Gatekeeper is left: bot {i} takes a sword that lies over there')
        if i is not None:
            blades = [i]
    if not lie:
        r.mem.pop('lie_t', None)
    for i in blades:
        r.order(i, 'sword', why='has the sword' if r.hands.holds(i, r.now) else 'takes the sword')
    kite(r, [i for i in r.pose if i not in blades], 'blue_knight')
    # (bench: he had come after the last sword was gone, none lay there for him, and they ran from him till the end of time. The way on is the Ogres')
    if lie or blades:
        r.mem.pop('no sword', None)
    elif r.now - r.mem.setdefault('no sword', r.now) > 6.0:
        return False
    theirs = r.obj[FAR[0][2]]
    for n, b in enumerate(sorted(r.free(), key=lambda b: b.i)):
        guard(r, b.i, nest(r, 'over there', theirs, 24.0, 'obj_farside', n, (FAR[0][1],)), 'keeps away from him', 4.0, 60.0)
    return True


def after_it(r, far):
    """Everybody is over: the Ogres, then the door."""
    door = r.obj[L + '.no_exit_door']
    if dev(r, L + '.no_exit_door') > 0.5:
        if idle(r) > 20.0 or r.you is None:
            i = min((b.i for b in r.free()), default=None)
            if i is not None:
                line(r, i, [(door[0], door[1] - 6.0, door[2]), (door[0], door[1] + 9.0, door[2])], 'opens the way')
        return r.with_you(6.0)
    at = r.obj[FAR[0][2]]
    ogres = sorted((d2(e['pos'], at), e['pos']) for _, e, n in r.enemies(lambda n: n in ('sq_boss_left', 'sq_boss_right')))
    for n, b in enumerate(sorted(r.free(), key=lambda b: b.i)):
        if ogres:                                                   # they do not always come: then they are gone to, all at the nearer one
            foe = ogres[0][1]
            spot = sight_spot(r, b.i, foe, r.pose[b.i], 22.0, 13.0, 52.0, avoid=[p for i, p in r.pose.items() if i != b.i]) or approach(r, b.i, foe)
            if spot is not None:
                stand(r, b.i, spot, 'at the Ogres', 1.0, burst=True)
                continue
        stand(r, b.i, r.around((at[0], at[1] + 5.0, at[2]), n, 5, 7.0), 'the Ogres', 6.0, burst=bool(ogres))


CLAWS = ('thrall', 'exploder', 'dredge', 'cleaver')


def close(r, e, name, d, m=11.0):
    """Claws and blades that are nearly here come before anything else; so does what is upon you."""
    return -60.0 if d < m and any(x in name for x in CLAWS) else -20.0 if at_you(r, e) else 0.0


def bridge_bias(r, b, o, name, e, me, d):
    if name.startswith('sq_blue_knight') or 'final_blue' in name:
        return None                                                 # nothing but the sword hurts them
    if far_side(me) != far_side(e['pos']):                          # over the chasm: what is at the throat of who is over there alone
        near_him = min((d2(q, e['pos']) for q in [*r.pose.values(), *([r.you] if r.you is not None else [])] if far_side(q) == far_side(e['pos'])), default=99.0)
        return None if d > 110.0 or near_him > 40.0 else -10.0 if near_him < 15.0 else 0.0
    c = close(r, e, name, d)
    if c:
        return c
    if name == 'sq_red_knight':
        return -30.0 if r.mem.get('red') else None                  # (he is let come first)
    if 'boss' in name:
        return -20.0
    if 'thrall' in name or 'exploder' in name:
        return -8.0
    if 'wizard' in name:
        return -8.0
    return 0.0


def over_the_bridge(r, b, me, now):
    """With the sword: to the bridge, over it when it stands, at the Gatekeeper."""
    end = r.obj['specops_lens_bridge.o_bridge6']
    a = r.obj['specops_lens_bridge.o_bridge0']
    if me[1] < a[1] - 3.0:                                          # still on the near side: to its edge
        stands = all(dev(r, f'specops_lens_bridge.o_bridge{k}') > 0.5 for k in range(7))
        if not stands or not r.mem.get('places', True) or abs(me[0] - a[0]) > 2.0 or me[1] < a[1] - 9.0:
            return r.hands.walk(b, me, (a[0], a[1] - 5.5, r.obj[NEAR[0][2]][2]), now, near=0.7, look=math.pi / 2)
    if me[1] < end[1] + 5.0:
        return r.hands.walk(b, me, (end[0], end[1] + 7.0, end[2] + 1.0), now, straight=True)
    foes = sorted(((d2(me, e['pos']), e['pos']) for _, e, n in r.enemies(lambda n: n.startswith('sq_blue_knight') or 'final_blue' in n) if far_side(e['pos'])))
    left = r.hands.left(b.i, now)
    post = r.mem.get('blade post')
    if post:                                                        # a totem nobody stands at: there first, and back to it before ten seconds are over
        at, box, seen = r.obj[post[0]], r.vol[post[1]], r.mem.setdefault('touched', {})
        if attended(r, (b.i, post[0]), in_box(me, box, -1.0)):
            seen[post[0]] = now
        if now - seen.get(post[0], -99.0) + d2(me, at) / RUN_MS > TOTEM_S - 1.4:
            return r.hands.walk(b, me, at, now, near=1.5)
    if foes:
        return duel(r, b, me, foes[0][1], now, left)
    rest = sorted(((d2(me, e['pos']), e['pos']) for _, e, n in r.enemies(lambda n: 'boss' not in n) if far_side(e['pos'])))
    if rest and rest[0][0] < (22.0 if left > 5.0 else 7.0):          # (he is dead: the sword is good for the others as well)
        return duel(r, b, me, rest[0][1], now, left)
    return r.hands.walk(b, me, (end[0] + 3.0, end[1] + 18.0, end[2]), now, near=2.0)


def duel(r, b, me, him, now, left):
    """Blow after blow; hit hard it steps back until its health is there again, as long as the sword lasts."""
    claws = sorted((d2(me, e['pos']), e['pos']) for _, e, _ in r.enemies(lambda n: any(x in n for x in CLAWS)) if abs(e['pos'][2] - me[2]) < 4.0)
    if claws and claws[0][0] < 3.6 and d2(me, him) > 4.0:             # what is at its throat first: one blow each
        return r.hands.strike(b, me, claws[0][1], now)
    hits = [(t, d) for t, d in getattr(b, 'dmg_taken', ()) if now - t < 6.0]
    k = r.mem.setdefault('back', {})
    if sum(d for _, d in hits) > 105.0 and left > 13.0:             # (with little of the sword left he stays at him: the next sword is a minute and a half away)
        k.setdefault(b.i, now)
    if b.i in k and (not any(now - t < 4.0 for t, _ in hits) or left < 11.0 or now - k[b.i] > 7.0):
        k.pop(b.i)
    if b.i not in k:
        return r.hands.strike(b, me, him, now)
    d = d2(me, him)
    if d > 16.0:
        return {'yaw': math.atan2(him[1] - me[1], him[0] - me[0]), 'pitch': 0.0, 'speed': 0.0}
    old = r.mem.setdefault('back_to', {}).get(b.i)
    if old is None or now - old[1] > 1.5:
        can = [p for _, p in r.spots(me, 15.0) if d2(p, him) > d + 1.0]
        to = max(can, key=lambda p: d2(p, him) - 0.6 * d2(p, me) - (8.0 if passes(me, p, him, 5.0) else 0.0) + (0.0 if r.sees(him, p) else 3.0), default=None)
        r.mem['back_to'][b.i] = old = (to, now)
    return r.hands.walk(b, me, old[0], now, near=0.8) if old[0] else r.hands.strike(b, me, him, now)


# ---- 4: the hall ---------------------------------------------------------------------------------------------------------------------
def hall_way(r):
    v = r.vol
    return [r.floor(q, 9.0) or q for q in (mid(v['tv_enc_start']), r.obj['no_wall_device_1'], r.obj['no_wall_device_2'], mid(v['tv_enc_end']), mid(v[HA + '.tv_raid1_lens_hall_complete']))]


def hall(r):
    """The hall: with you, the Shriekers first."""
    way = hall_way(r)
    if r.you is not None and (LEAD or idle(r) > 20.0):
        k = 1 if dev(r, 'no_wall_device_1') > 0.5 else 2 if dev(r, 'no_wall_device_2') > 0.5 else 4
        a, q = way[k - 1], way[k]
        n_ = max(1.0, d2(a, q))
        back = 0.0 if k == 4 else 7.0                               # (a wall stands: before it)
        at = tuple(q[c] + (a[c] - q[c]) * min(1.0, back / n_) for c in range(3))
        # (what comes next begins at the end of the hall: whoever is still at its beginning would be behind a wall)
        behind = d2(r.you, way[4]) > 32.0
        if LEAD and idle(r) < (BEHIND_S if k == 4 and behind else GO_ON_S):
            return lead(r, at, 'leads you down the hall')
        for n, b in enumerate(sorted(r.free(), key=lambda b: b.i)):
            stand(r, b.i, r.around(at, n, 5, 2.0), 'goes ahead', 2.5)
        return None
    return r.with_you(6.0)


def may_be(r, p):
    """May somebody who comes back be put there? In the hall: this side of the bridge's door, which has shut, and not behind a wall that still
    stands. (The walking map knows neither: they were put behind that door and were out of the raid.)"""
    if r.part[0] == HA:
        door, one, two = r.obj.get(L + '.no_exit_door'), r.obj['no_wall_device_1'], r.obj['no_wall_device_2']
        if door and p[1] < door[1] + 7.0:
            return False
        return not (dev(r, 'no_wall_device_1') > 0.5 and p[1] > one[1] - 4.0 or dev(r, 'no_wall_device_2') > 0.5 and p[1] > two[1] - 4.0)
    return True


def hall_bias(r, b, o, name, e, me, d):
    if 'turret' in name:
        return -14.0
    return -5.0 if d < 14.0 else 0.0


# ---- 5: Ir Yut -----------------------------------------------------------------------------------------------------------------------
def council(r):
    """Ir Yut: both sides at once, then all at her."""
    pit = mid(r.vol['tv_start_encounter'])
    begun = r.mem.get('begun') or any(r.alive(n) for n in ('sq_left_wizard', 'sq_right_wizard', 'sq_turret_left', 'sq_turret_right')) \
        or r.squad('sq_kneeling_knight_1').get('engaged') or r.squad('sq_kneeling_knight_2').get('engaged')
    r.mem['begun'] = bool(begun)
    came = r.mem['came'] = r.mem.get('came') or any(r.alive(n) for n in ('sq_left_wizard', 'sq_right_wizard', 'sq_turret_left', 'sq_turret_right'))
    if begun and not came and r.now - r.mem.setdefault('begun_t', r.now) > 6.0:
        # (bench, you standing still: her two Knights were awake, everybody at his side, and nothing came: it begins where one comes down from the
        # crystal room, and they had all jumped over that place)
        for n, b in enumerate(sorted(r.free(), key=lambda b: b.i)[:2]):
            stand(r, b.i, (pit[0] + (0.0, 2.0)[n], pit[1] + (0.0, 3.0)[n], pit[2]), 'where it begins', 1.5, rush=True)
    if not begun:
        go = r.you is not None and (r.you[0] > pit[0] - 4.0 or LEAD and d2(r.you, pit) < 16.0 and r.now - r.mem.setdefault('in her room', r.now) > 4.0) or idle(r) > 30.0
        if LEAD and not go and r.you is not None:
            return lead(r, r.floor((pit[0] - 13.0, pit[1], pit[2] + 11.0), 5.0) or (pit[0] - 13.0, pit[1], pit[2] + 11.0), 'leads you to her')
        for n, b in enumerate(sorted(r.free(), key=lambda b: b.i)):
            if go:
                stand(r, b.i, r.around((pit[0] + 14.0, pit[1], pit[2] + 3.0), n, 5, 6.0), 'into the arena', 4.0)
            else:
                r.order(b.i, 'with you', r=7.0)
        return
    sealed = r.hop('ho_invulnerable')
    if not sealed:
        # she can be killed: along the front of the crystal room, each where it sees her, everything at her
        her = next((e['pos'] for _, e, n in r.enemies(lambda n: n == 'sq_boss')), None)
        for n, b in enumerate(sorted(r.free(), key=lambda b: b.i)):
            front_, spot = before(26.0, (-18.0, 18.0, -12.0, 12.0, 15.0)[n % 5]), None
            if her is not None:                                     # (the nearest place to where it is, not one on the other side of the arena)
                near = [p for j, p in r.pose.items() if j != b.i]
                spot = sight_spot(r, b.i, her, r.pose[b.i], 18.0, 8.0, 50.0, avoid=near) or approach(r, b.i, her, 8.0)
            stand(r, b.i, spot or front_, 'at her', 1.2 if spot else 4.0, burst=True, rush=d2(r.pose[b.i], spot or front_) > 30.0)
        return
    left = [n for n in ('sq_left_wizard', 'sq_turret_left') if r.alive(n)]
    right = [n for n in ('sq_right_wizard', 'sq_turret_right') if r.alive(n)]
    # where you are one fewer has to be; a side that is done sends its bots to the other one
    you_left = r.you is not None and outside(r.you) > 6.0 and to_left(r.you) > 12.0
    you_right = r.you is not None and outside(r.you) > 6.0 and to_left(r.you) < -12.0
    n = len(r.free())
    if not left and not right:                                      # (they have not come out yet)
        want = {'left': n - n // 2, 'right': n // 2}
    elif not left:
        want = {'left': 0, 'right': n}
    elif not right:
        want = {'left': n, 'right': 0}
    else:
        want = {'left': n // 2, 'right': n // 2}
        if you_left:
            want['right'] = n - want['left']
        elif you_right:
            want['left'] = n - want['right']
    chamber = AT.halls
    front = {'left': before(36.0, 28.0, AT.floor + 2.0), 'right': before(36.0, -28.0, AT.floor + 2.0)}
    got = r.share([(s, chamber[s], want[s]) for s in ('left', 'right')], 'sides')
    for k, (i, s) in enumerate(sorted(got.items())):
        wiz, tur = f'sq_{s}_wizard', f'sq_turret_{s}'
        up_ = r.alive(tur) and not r.alive(wiz)                     # the Wizard first, from the arena; then up to the hall's Shrieker
        at = chamber[s] if up_ else front[s]
        foe = next((e['pos'] for _, e, n in r.enemies(lambda n, w=tur if up_ else wiz: n.startswith(w))), None)
        spot = None
        if foe is not None and d2(r.pose[i], at) < 25.0:            # it is on that side: to where it sees the one that has to die
            near = [p for j, p in r.pose.items() if j != i]
            spot = sight_spot(r, i, foe, at, 16.0, 6.0, 45.0, avoid=near) or approach(r, i, foe, 6.0)
        stand(r, i, spot or r.around(at, k, 3, 3.0), f'the {s} side' + (': the Shrieker' if up_ else ''), 1.2 if spot else 5.0, side=s, burst=r.alive(wiz) or up_)
    r.with_you(7.0)


def council_bias(r, b, o, name, e, me, d):
    if name == 'sq_boss':
        return None if r.hop('ho_invulnerable') else -60.0
    if 'wizard' in name:
        return -30.0 if o.get('side') and o['side'] in name else -14.0
    if 'turret' in name:
        return -26.0 if o.get('side') and o['side'] in name else 0.0
    if 'boomer' in name:
        return -16.0
    if 'thrall' in name:
        return -8.0 if d < 14.0 else 0.0
    return -4.0 if d < 15.0 else 0.0


# ---- 6: Crota ------------------------------------------------------------------------------------------------------------------------
ORB = 'dark_lens.o_lens_attack'
CLEAR_S = 14.0                  # s a sword may lie there while the Boomers are shot down (ours)
SIDES = {'sq_knights_boomer_left': 'left', 'sq_knights_boomer_right': 'right'}      # whose tower one sees from the hall on that side of the crystal
# (from the crystal room one does not)


def sides(r, busy):
    """Two for each Boomer that lives, the nearest ones, until it is dead; one less where you are already. -> {bot: name of its Boomer}"""
    k, up = r.mem.setdefault('sides', {}), {n: e['pos'] for _, e, n in r.enemies(lambda n: n in SIDES)}
    free = [b.i for b in r.free() if b.i not in busy]
    for i in [i for i, n in k.items() if n not in up or i not in free]:
        del k[i]
    for n in sorted(up, key=lambda n: -sum(v == n for v in k.values())):
        at = AT.halls[SIDES[n]]
        need = min(2, max(1, len(free) - 1) if len(up) < 2 else max(1, len(free) // 2)) - (1 if r.you is not None and d2(r.you, at) < 22.0 else 0)
        have = [i for i, v in k.items() if v == n]
        for i in have[max(0, need):]:
            del k[i]
        rest = [i for i in free if i not in k]
        for i in sorted(rest, key=lambda i: r.way(r.pose[i], at))[:max(0, need - len(have))]:
            k[i] = n
            r.say(f"raid: bot {i} goes for the Boomer on the {'left' if 'left' in n else 'right'}")
    return {i: (n, up[n]) for i, n in k.items()}


def drops(r):
    """The walking map has no way out of the window; a Guardian just jumps. One way, twelve metres down, once his fight has begun."""
    nm = getattr(r.B.NAV, 'nm', None)
    if nm is None or r.keep.get('drops') is nm:
        return
    r.keep['drops'] = nm
    for a, b in AT.drops:
        i, j = nm.locate_all(*a, 1.0, 1), nm.locate_all(*b, 1.0, 1)
        if i and j and abs(i[0][1][2] - a[2]) < 2.0 and abs(j[0][1][2] - b[2]) < 2.0:
            nm.jump[i[0][0]].append((j[0][0], a, b, 'link'))
    nm.links_changed()
    r.ways.clear()


def crota(r):
    """Crota: at the crystal with you; Boomers, Swordbearer, sword, and the Oversoul before everything."""
    glyph = mid(r.vol['tv_start_encounter_glyph'])
    if not r.alive('sq_ultra_knight') and not r.mem.get('fight'):
        for n, b in enumerate(sorted(r.free(), key=lambda b: b.i)):
            stand(r, b.i, r.around(glyph, n, 5, 4.0), 'at the crystal', 1.2)
        return
    r.mem['fight'] = True
    drops(r)
    s = swords(r, 'sq_knights_red_center')
    if r.up(ORB) is not None:                                       # the Oversoul: nothing else counts
        r.targets_up[ORB] = r.obj[ORB]
        for b in r.free():
            # from where it stands; who has not seen it for a second and a half goes to the next window, and out into the arena when none shows it
            k = r.mem.setdefault('orb', {}).setdefault(b.i, {'t': r.now, 'n': -1, 'at': None})
            v = b.los_seen.get(('o', ORB))
            if v and v[0] and r.now - v[1] < 0.6:
                k['t'] = r.now
            elif r.now - k['t'] > 1.5:
                k['n'] += 1
                down = before(22.0, 0.0, AT.floor + 1.0)
                ways = [*sorted(AT.posts[:4], key=lambda p: d2(p, r.pose[b.i])), down] if outside(r.pose[b.i]) < 10.0 else [down, *AT.posts[:4]]
                k['at'] = r.floor(ways[(k['n'] + (b.i % 2)) % 5], 4.0)
                k['t'] = r.now + d2(k['at'], r.pose[b.i]) / 5.0
            r.order(b.i, 'shoot', key=('o', ORB), here=k['at'] is None, at=k['at'], why='the Oversoul')
        return
    r.mem.pop('orb', None)
    him = next((e['pos'] for _, e, n in r.enemies(lambda n: n == 'sq_ultra_knight')), None)
    busy = {i for i in r.pose if r.hands.holds(i, r.now)}
    stays = his_place(r, him)
    if s and s['who'] is None:
        # it lies there for a good while and burns down fast in the hand: with a Boomer still up, he goes first
        lain, booms = r.now - s['t'], [1 for _, e, n in r.enemies(lambda n: n in SIDES)]
        # (bench: three swords in a row were seventeen metres from him when he went to his other place. He is about to go: then it waits for that,
        # as long as the sword will still lie there)
        need = 4.0 + (1.1 * r.way(s['at'], foot(r, him)) / RUN_MS if him is not None else 0.0) + 8.0
        goes = him is not None and stays < need and stays + 3.0 < s['left'] - 4.0
        t = taker(r, s, [i for i in r.pose if i not in busy]) if (not booms or lain > CLEAR_S) and not goes or r.mem.get('taker', (0, 0))[1] == s['thing'] else None
        if t is not None:
            busy.add(t)
    for i in busy:
        r.order(i, 'sword', why='has the sword' if r.hands.holds(i, r.now) else 'takes the sword')
    who = s['who'] if s else None
    blade = r.you if who == 0 else r.pose.get(who) if who else None
    r.mem['blade'] = tuple(blade[:3]) if blade is not None else None
    if blade is None:                                               # (a new sword, a new count; it went before he knelt: they begin earlier the next time)
        k = r.mem.setdefault('open', {})
        if k.get('on') and not k.get('knelt') and k.get('since') is not None and 3.0 < r.now - k['since'] < 30.0:   # (a second time with one sword teaches nothing)
            r.keep['shields'] = [*r.keep.get('shields', []), min(18.0, r.now - k['since'] + 1.0)][-4:]
            r.say(f"raid: the sword is gone and he never knelt; the next sword finds him {shield_s(r):.1f} s after they open up")
        k.update(on=False, since=None, knelt=False)
    ogres = r.alive('sq_ogre_left') or r.alive('sq_ogre_right')     # (they go down before anything else is done, with all there is)
    now_ = him is not None and blade is not None and shield_time(r, blade, him)  # the blade is nearly there: his shield has to go
    r.mem['now'] = now_
    first = {True: first_of(r, True), False: first_of(r, False)}
    side = {} if now_ else sides(r, busy)
    for n, b in enumerate(sorted(r.free(), key=lambda b: b.i)):
        if b.i in side:                                             # the Boomer on its side, from the room there
            name, foe = side[b.i]
            at = sight_spot(r, b.i, foe, AT.halls[SIDES[name]], 17.0, 4.0, 115.0, avoid=[p for i, p in r.pose.items() if i != b.i])
            stand(r, b.i, at or AT.halls[SIDES[name]], 'takes the left Boomer' if 'left' in name else 'takes the right Boomer', 0.9 if at else 3.5, burst=True)
            continue
        foe = him if now_ else first[n % 2 == 0 and s is None]       # (half of them for the next sword, the others for what shoots at them all)
        # whoever counts most now: each of them stands where he sees him
        near = [p for i, p in r.pose.items() if i != b.i]
        at = None
        if now_ and d2(r.pose[b.i], AT.posts[4]) > 16.0:              # (from the side rooms one sees him as well)
            at = sight_spot(r, b.i, foe, r.pose[b.i], 10.0, 4.0, 115.0, avoid=near)
        at = at or (sight_spot(r, b.i, foe, AT.posts[4], 11.0, 4.0, 115.0, avoid=near) if foe is not None else None)
        at, rad = (at, 0.9) if at else (AT.posts[n % 5], 3.5)
        stand(r, b.i, at, 'at him' if now_ else ('covers you' if who == 0 else 'in the window'), rad, burst=now_ or ogres, save=not now_ and not ogres)


def his_place(r, him):
    """He stands at one of three places and goes to the next after a while: how long he still stays where he is, from how long he stayed before (the first
    time: STAYS_S)."""
    k = r.mem.setdefault('his place', {'at': None, 't': r.now})
    if him is None:
        return 99.0
    if k['at'] is None or d2(him, k['at']) > 9.0:
        if k['at'] is not None and r.now - k['t'] > 15.0:
            r.keep['stays'] = [*r.keep.get('stays', []), r.now - k['t']][-5:]
            r.say(f"raid: he goes to his next place after {r.now - k['t']:.0f} s")
        k.update(at=tuple(him[:3]), t=r.now)
    had = sorted(r.keep.get('stays', [])) or [STAYS_S / min(1.0, max(0.5, r.hands.speed))]
    left = had[len(had) // 2] - (r.now - k['t'])
    # (bench: once he rages he stays where he is for good, and "he is about to go, the sword waits" was true for ever: seven swords in a row lay
    # there until they were gone. Long over his time he is not about to go)
    return left if left > -OVER_S else 99.0


def foot(r, him):
    """The floor he stands on."""
    p = (him[0], him[1], him[2] - 1.0)
    nm = getattr(r.B.NAV, 'nm', None)
    return r.hands.under(nm, p) if nm is not None else p             # (the floor at his height: the pit is right below his places at the sides)


def first_of(r, sword):
    """Who has to go first of those in his arena: the Swordbearer once he is out in the middle (sword), Ogres, Boomers; else whoever is nearest to
    the window."""
    foes = [(n, e['pos']) for _, e, n in r.enemies(lambda n: n != 'sq_ultra_knight')]
    red = [lambda n, p: n == 'sq_knights_red_center' and outside(p) < 54.0]
    big = [lambda n, p: 'ogre' in n, lambda n, p: 'boomer' in n]
    for test in red + big if sword else big + red:
        got = [p for n, p in foes if test(n, p)]
        if got:
            return min(got, key=lambda p: d2(p, AT.posts[4]))
    return min((p for _, p in foes), key=lambda p: d2(p, AT.posts[4]), default=None)


def shield_time(r, blade, him):
    """Open up on his shield so that it breaks as the one with the sword gets to him: when his way there takes no longer than the shield did the last
    times. Once begun they go on."""
    k, e = r.mem.setdefault('open', {}), next((e for _, e, n in r.enemies(lambda n: n == 'sq_ultra_knight')), None)
    if e is not None and kneels(r, e):
        if k.get('since') is not None:                               # how long it took this time
            took = r.mem['knee']['t'] - k['since']
            if 1.0 < took < 30.0 and not k.get('again'):
                r.keep['shields'] = [*r.keep.get('shields', []), took][-4:]
                r.say(f"raid: his shield took {took:.1f} s; the next sword finds him {shield_s(r):.1f} s after they open up")
            k['since'] = None
        k.update(on=False, knelt=True, again=True, t=r.now)
        return False                                                # (nothing but the sword hurts him now)
    if r.now - k.get('t', -99.0) > 3.0:                             # (another sword: the first time he is opened for it)
        k['again'] = False
    k['t'] = r.now
    # (bench, with the game slower than it should be: he knelt with the sword still 30 m off, every first time. The way takes longer when the game
    # is slow; and too late costs a second or two, the one with the sword waits out of his sight, too early costs the whole knee)
    left = r.way(blade, foot(r, him))
    cur = (r.mem['sword'].get('cur') or {}).get('thing')
    if r.mem.get('sword way') != cur:
        r.mem['sword way'] = cur
        r.say(f'raid: from the sword to him it is {left:.0f} m (he is at {[round(v) for v in him[:3]]})')
    if left / (RUN_MS * min(1.0, max(0.5, r.hands.speed))) < shield_s(r) or k.get('on'):
        if not k.get('on'):
            k.update(on=True, since=r.now)
            r.say(f'raid: everybody at his shield: the sword has {left:.0f} m to go')
        return True
    return False


def shield_s(r):
    """Seconds from their first shot at his shield to his knee, when a sword is on its way: the middle one of the last times (a quick one is a shield that
    was half gone already)."""
    had = sorted(r.keep.get('shields') or [SHIELD_S])
    return had[(len(had) - 1) // 2]


def crota_bias(r, b, o, name, e, me, d):
    if name == 'sq_ultra_knight':
        return -80.0 if r.mem.get('now') else None                  # (his shield comes back: before its time it is a waste, and he kneels for nobody)
    if r.mem.get('now') and d > 12.0:
        return None
    if name == 'sq_knights_red_center':
        # (he is let come: where he falls his sword lies, and the crystal room is where somebody takes it)
        return -30.0 if outside(e['pos']) < 46.0 or d < 40.0 else 20.0
    if 'boomer' in name:
        return -40.0
    if 'ogre' in name:
        return -55.0
    if any(x in name for x in CLAWS):
        return -60.0 if d < 9.0 else -14.0 if d < 14.0 else -2.0
    blade = r.mem.get('blade')                                      # who shoots at the one with the sword: he runs through all of them
    if blade is not None and d2(blade, e['pos']) < 45.0 and r.sees(e['pos'], blade):
        return -16.0
    return -4.0 if d < 20.0 else 0.0


def kneels(r, e):
    """Is Crota's shield gone? Then he is on his knee, and only then the sword hurts him. From the game's own word on the last hit he took:
    what was left of his shield before it and what it took."""
    p, k = e.get('pool'), r.mem.setdefault('knee', {'had': False, 't': -99.0})
    if p and p[1] > 1.0:
        k['had'] = True
    if p and k['had'] and p[1] - p[3] <= 1.0 and p[4] > k['t'] + KNEE_S + 2.0:
        k['t'] = p[4]
        r.say('raid: Crota is on his knee')
    return r.now - k['t'] < KNEE_S


def nook(r, i, me, him):
    """Where the one with the sword waits until Crota kneels: near enough to be with him at once, and where neither he nor anybody else sees it. It keeps
    the place it has as long as he does not see it there."""
    k = r.mem.setdefault('nook', {}).get(i)
    if k and r.now - k[1] < (1.0 if k[0] else 3.0):
        return k[0]
    if k and k[0] and k[2] == tuple(round(v) for v in him[:2]) and not r.sees(him, k[0]):
        r.mem['nook'][i] = (k[0], r.now, k[2])
        return k[0]
    at, foes = foot(r, him), sorted((d2(him, e['pos']) - (60.0 if 'boomer' in n else 0.0), e['pos']) for _, e, n in r.enemies(lambda n: n != 'sq_ultra_knight'))[:7]
    can = []
    for _, p in r.spots(at, 22.0):
        d = d2(p, him)
        if WAIT_M - 1.0 < d < 22.0:
            can.append((9.0 * r.sees(him, p) + 0.4 * d + 0.3 * d2(p, me), p))
    can = sorted((c + sum(2.5 for _, q in foes if r.sees(q, p)), p) for c, p in sorted(can)[:16])
    best = min(((c + 0.5 * r.way(me, p) + 0.8 * r.way(p, at), p) for c, p in can[:4]), default=(0.0, None))
    r.mem['nook'][i] = (best[1], r.now, tuple(round(v) for v in him[:2]))
    return best[1]


def at_crota(r, b, me, now):
    """With the sword: near him, out of his reach and of everybody's sight; at him while he kneels, and away again."""
    e = next((e for _, e, n in r.enemies(lambda n: n == 'sq_ultra_knight')), None)
    if e is None:
        return None
    him, h = e['pos'], r.hands.holds(b.i, now)
    known = r.mem.get('knee', {}).get('had')
    if kneels(r, e) or not known and now - h['t'] > 14.0:              # (nothing is known of his shield: after a while he is hit all the same)
        return r.hands.strike(b, me, him, now, high=2.2)
    at = foot(r, him)
    left, d = r.way(me, at), d2(me, him)
    rest = nook(r, b.i, me, him)
    if rest is not None and d2(me, rest) > 0.9:
        return r.hands.walk(b, me, rest, now, near=0.6, look=math.atan2(him[1] - me[1], him[0] - me[0]))
    if rest is None and left > WAIT_M + 1.5:
        return r.hands.walk(b, me, at, now, near=0.8, look=math.atan2(him[1] - me[1], him[0] - me[0]))
    if rest is None and d < WAIT_M - 3.0:                           # too near: he swings at whoever is
        k = r.mem.setdefault('off', {}).get(b.i)
        if k is None or now - k[1] > 1.0:
            can = [p for _, p in r.spots(me, 12.0) if WAIT_M - 1.0 < d2(p, him) < WAIT_M + 4.0]
            k = r.mem['off'][b.i] = (min(can, key=lambda p: d2(p, me) + (6.0 if passes(me, p, him, 4.0) else 0.0), default=None), now)
        if k[0]:
            return r.hands.walk(b, me, k[0], now, near=0.6)
    return {'yaw': math.atan2(him[1] - me[1], him[0] - me[0]), 'pitch': 0.0, 'speed': 0.0}


# ---- the hands -----------------------------------------------------------------------------------------------------------------------
BLADES = {L: over_the_bridge, F: at_crota}


def steer(r, b, me, now):
    """A bot with a sword, on its way to one, or on a way the walking map does not know: the whole step; None: the brain's own."""
    h = r.hands.holds(b.i, now)
    if h:
        fn = BLADES.get(r.part[0])
        return fn(r, b, me, now) if fn else None
    if b.i in r.hands.jobs:
        return r.hands.work(b, me, now)
    o = r.orders.get(b.i) or {}
    if o.get('job') == 'line':
        return r.hands.walk(b, me, o['way'][o['n']], now, straight=o['n'] > 0)
    return None


PARTS = {H: hellmouth, A_: abyss, L: bridge, HA: hall, C: council, F: crota}
BIAS = {A_: abyss_bias, L: bridge_bias, HA: hall_bias, C: council_bias, F: crota_bias}
STEER = {p: steer for p in PARTS}
