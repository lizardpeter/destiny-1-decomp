# SPDX-License-Identifier: GPL-2.0-or-later
"""King's Fall for the bots: the Hall of Souls.

raid.py has the clock, the jobs and the shooting; here is what the first part of this raid asks of a fireteam. What stands where comes from the raid itself
(raid.json), the places from your own game files (content/generated/bundles-export/raid_epiphany.places.json). In the parts after it the bots stay with you.

Two go for the Relics by themselves, one to the left and one to the right, and stay on their side for all six statues. Some lie where nobody can walk: over a
chasm, on a pillar. The places file may have the leap for each of them (extra.leaps: take-off, highest point, landing). Back at the statue the first waits for
the second: once one Relic is down there are five seconds for the other. Take one yourself and the bot that wanted it stays with the others. Each of the two has
somebody with him, out and home again; the rest hold the steps: the walls first (nobody gets past them), then the Taken. All six hum: over the court to the
Portal, in front of you.

What a bot carries it takes with the game's own request (hands.py); that he used the statue is told to the raid's scripts (raid/raid_hands.mjs), for no console
does it for him. Every choice of numbers here is ours.
"""
import math

HALL = 'ring_of_blood_phase'
WORLD = 'raid_epiphany'
FAR_M = 90.0             # m they shoot over in these rooms
GRAB_M = 2.7             # m from a bot's chest: from here it asks for a Relic (a sword was given from 3.1 m)
USE_S = 1.1              # s it holds the use at a statue
STANDS_S, HANG_S = 1.6, 3.7      # s it takes to pick one up beside which it stands; s it stays by one it leaps for before it comes down and tries again
AGAIN_S = 9.0            # s it holds Square at one without getting it: then once more from the start
THROW_M, THROW_S = 13.0, 14.0    # m within which a Phalanx of the Taken throws whoever is before him (open value); s one who carries waits at most for him to fall
THROWERS = ('interference', 'anchors', 'defenders')      # the Hall's squads of them
YOURS_S, YOURS_M = 4.0, 14.0     # so long a Relic is left to you when you are this near it
HURRY_S = 8.0            # s left on the clock: a Relic is put down whether or not the other one is there
SET_S = 24.0             # s they wait for each other before the first Relic of a statue is taken
KEY, USE = 'epiphany_statue_lock[%d].key_object[%d]', 'epiphany_statue_lock[%d].interact_object[%d]'
STATUE_WALL, START_WALL, END_WALL = 'o_statue_barrier', 'o_hallway_start_barriers[%d]', 'o_hallway_end_barriers[%d]'
AWAY_M = 400.0           # m from the statues: no longer the Hall
SIDE = ('left', 'right')


def d2(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1])


def mid(v):
    return tuple((v[0][k] + v[1][k]) / 2 for k in range(3))


def in_box(p, v, more=0.0):
    return p is not None and all(v[0][k] - more <= p[k] <= v[1][k] + more for k in range(2)) and v[0][2] - 2.0 - more <= p[2] <= v[1][2] + 2.0 + more


# ---- what the raid's rows say ----------------------------------------------------------------------------------------------------------
def place(r, name):
    """Where an object is (several encounters have one of the same name: the places file has those as name@encounter)."""
    return r.obj.get(name) or r.obj.get(f'{name}@ring_of_blood')


def holder(r, name):
    """In whose hands it is: None (nobody's), 0 (yours), a bot's number (raid/raid_hands.mjs gives each bot a key of its own)."""
    k = (r.st.get('held') or {}).get(name)
    if k is None:
        return None
    if isinstance(k, str) and len(k) == 16 and k.endswith('0bcb'):
        return int(k[:2], 16)
    mine = [i for i, h in r.hands.has.items() if h.get('what') == name and i]           # (the report came with your key, and one of them has it)
    return mine[0] if mine else 0


def clock(r, name):
    """Seconds left on an object's clock; None: it has none that runs."""
    o = r.up(name)
    return None if not o or o.get('left') is None else o['left'] - (o.get('up_s') or 0.0)


def statue(r):
    """The statue whose Relics are out."""
    return next((i for i in range(6) if any(r.up(KEY % (i, k)) for k in range(4)) or any(r.up(USE % (i, n)) for n in (0, 1))), None)


def walls(r):
    """The Taken's walls that stand, and the line each of them is on the floor: {name: (x1, y1, x2, y2)}."""
    return {n: w for n, w in ((r.places_.get('extra') or {}).get('walls') or {}).items() if r.up(n)}


def crosses(a, b, w):
    x1, y1, x2, y2 = w
    d = (b[0] - a[0]) * (y2 - y1) - (b[1] - a[1]) * (x2 - x1)
    if abs(d) < 1e-9:
        return False
    t = ((x1 - a[0]) * (y2 - y1) - (y1 - a[1]) * (x2 - x1)) / d
    u = ((x1 - a[0]) * (b[1] - a[1]) - (y1 - a[1]) * (b[0] - a[0])) / d
    return 0.0 < t < 1.0 and -0.05 <= u <= 1.05


def beyond(a, w):
    """Which side of a wall a place is on: 1 or -1."""
    return 1 if (w[2] - w[0]) * (a[1] - w[1]) - (w[3] - w[1]) * (a[0] - w[0]) > 0.0 else -1


def learn(r):
    """Once: a point before either face of each wall, so that one can be aimed at (on the wall itself the wall would be in the way).
    -> the names the Hall of Souls needs that the places file does not have (then the bots stay with you there)."""
    for n, w in ((r.places_.get('extra') or {}).get('walls') or {}).items():
        at, k = place_any(r, n), math.hypot(w[2] - w[0], w[3] - w[1]) or 1.0
        if at:
            nx, ny = -(w[3] - w[1]) / k, (w[2] - w[0]) / k
            for s in (1, -1):
                r.obj[f'{n}|{s}'] = ((w[0] + w[2]) / 2 + s * nx * 0.9, (w[1] + w[3]) / 2 + s * ny * 0.9, at[2] + 1.8)
    need = ['epiphany_statue_lock[%d].o_receptacle_end' % i for i in range(6)] + [USE % (i, n) for i in range(6) for n in (0, 1)]
    # (the first statue has two Relics, the others four: of those only the two that hall_posts goes by)
    need += [KEY % (2, 0), KEY % (1, 3), STATUE_WALL, START_WALL % 0, START_WALL % 1, 'gateway.o_core_gateway']
    return [n for n in need if place(r, n) is None]


def place_any(r, name):
    return r.obj.get(name) or next((p for n, p in r.obj.items() if n.startswith(name + '@')), None)


# ---- giving jobs ----------------------------------------------------------------------------------------------------------------------
def stand(r, i, at, why, rad=1.2, **more):
    r.order(i, 'stand', at=r.floor(at, 5.0) or at, r=rad, why=why, own=True, **{'far': FAR_M, **more})


def guard(r, i, at, why, rad=6.0, reach=FAR_M, **more):
    r.order(i, 'guard', at=r.floor(at, 5.0) or at, thing=at, r=rad, reach=reach, why=why, own=True, **{'far': FAR_M, **more})


def shoot_wall(r, i, n, w, why):
    """At a wall of the Taken, from where it stands when it sees it."""
    r.order(i, 'shoot', key=('o', f'{n}|{beyond(r.pose[i], w)}'), near=24.0, why=why, own=True)
    r.targets_up[f'{n}|{beyond(r.pose[i], w)}'] = r.obj[f'{n}|{beyond(r.pose[i], w)}']


# ---- a thing is brought from where it lies to where it belongs ------------------------------------------------------------------------
def bring(r, i, name, goal, use=None, has=False):
    """This bot is to bring that thing there: goal, where it stands with it; use: the object it puts it into (None: carrying it there is all)."""
    way = ((r.places_.get('extra') or {}).get('leaps') or {}).get(name) or {'how': 'walk', 'at': r.floor(place(r, name), 6.0) or place(r, name)}
    r.mem.setdefault('fetch', {})[i] = {'name': name, 'at': tuple(place(r, name)), 'way': way, 'step': 'home' if has else 'go', 'has': r.now if has else None, 'goal': goal, 'use': use, 't': r.now, 'tries': 0}


def dropped(r, i):
    """It has nothing to bring any more."""
    j = r.mem.get('fetch', {}).pop(i, None)
    if j and j['has']:
        r.mem.setdefault('lost', {})[j['name']] = r.now
    r.hands.jobs.pop(i, None)
    if j and (r.hands.has.get(i) or {}).get('what') == j['name']:
        r.hands.has.pop(i)
    return j


def has_it(r, b, j, now):
    """It is in its hands: the game's own word."""
    j['has'] = now
    r.hands.has[b.i] = {'what': j['name'], 't': now, 'until': None}
    r.say(f"raid: bot {b.i} has the Relic, {now - j.get('near_t', now):.1f} s after it came to it")


def beside_it(r, b, j, p, now):
    """It holds Square at the Relic it is beside. True: it has it."""
    if not j['has'] and r.hands.grab(b, j, j['at'], p, now, GRAB_M):
        has_it(r, b, j, now)
    return bool(j['has'])


def hangs(r, b, j, p, now):
    """A leap for a Relic where nobody can stand: at its highest point it stays beside it until it has it. Its notes: not on yet."""
    if j['has'] or j['way']['how'] != 'leap' or d2(p, j['at']) > 0.7:
        return None
    return None if beside_it(r, b, j, p, now) or now - j.setdefault('hang_t', now) > HANG_S else j


def barred(r, i, me, to, reach=9.0):
    """A wall of the Taken across the next metres of its way."""
    up = walls(r)
    if not up:
        return None
    pts, left = [tuple(me[:3])] + [tuple(q) for q in ((r.hands.paths.get(i) or {}).get('way') or [to])], reach
    for a, b in zip(pts, pts[1:]):
        n = d2(a, b)
        if n > left:
            b = tuple(a[k] + (b[k] - a[k]) * left / n for k in range(3))
        for name, w in up.items():
            if crosses(a, b, w):
                return name
        left -= n
        if left <= 0.0:
            break
    return None


def again(r, i, j):
    """Once more from the start."""
    j.update(has=None, step='go', tries=j['tries'] + 1)
    for k in ('thing', 'asks', 'asked', 'ask_t', 'near_t', 'hold_t', 'hang_t', 'waits'):
        j.pop(k, None)
    r.hands.has.pop(i, None)


def thrower(r, i, me, j, now):
    """A Phalanx of the Taken by the next metres of his way, where one who is thrown falls."""
    left = clock(r, j['name'])
    if left is not None and left < way_home(r, j['name']) / 6.0 + 8.0 or now - j.get('waits', now) > THROW_S:
        return None
    foes = [e['pos'] for k, e, n in r.enemies(lambda n: any(w in n for w in THROWERS)) if d2(e['pos'], me) < 45.0]
    if not foes:
        return None
    pts, gone = [tuple(me[:3])] + [tuple(q) for q in ((r.hands.paths.get(i) or {}).get('way') or [])], 0.0
    for a, b in zip(pts, pts[1:]):
        n = max(1, int(d2(a, b) / 3.0))
        for k in range(1, n + 1):
            p = tuple(a[c] + (b[c] - a[c]) * k / n for c in range(3))
            for f in foes:
                d = d2(p, f)
                if d < THROW_M and abs(p[2] - f[2]) < 6.0:
                    u = ((p[0] - f[0]) / max(d, 0.3), (p[1] - f[1]) / max(d, 0.3))
                    if not r.level(p, (p[0] + 7.0 * u[0], p[1] + 7.0 * u[1], p[2])):
                        return f
        gone += d2(a, b)
        if gone > 14.0:
            break
    return None


def way_back(r, me, f):
    """Some steps away from him with floor all the way; None: there is no such way."""
    a = math.atan2(me[1] - f[1], me[0] - f[0])
    for k in (0.0, 0.5, -0.5, 1.0, -1.0, 1.5, -1.5):
        q = (me[0] + 5.0 * math.cos(a + k), me[1] + 5.0 * math.sin(a + k), me[2])
        if r.level(me, q):
            return q
    return None


def fetching(r, b, me, now):
    """The whole step of a bot that brings something, or None."""
    j = r.mem.get('fetch', {}).get(b.i)
    if j is None or (r.orders.get(b.i) or {}).get('job') != 'carry':
        return None
    H, way = r.hands, j['way']
    if not j['has'] and holder(r, j['name']) == b.i:
        j['has'] = now
    if j['has'] and holder(r, j['name']) is None and j['step'] not in ('down', 'wait') and now - j['has'] > 2.5:
        again(r, b.i, j)                                           # (he lost it: the raid lays it back where it was)
    if j['step'] == 'go':
        if way['how'] == 'walk':
            j['step'] = 'take'
        else:
            s = H.walk(b, me, way['from'], now, near=0.5)
            j['there'] = bool(s.get('there'))
            if j['there'] and not yours(r, j) and all_set(r):
                j['step'] = 'air'
            return s
    if j['step'] == 'air':
        s = H.fly(b, me, way, now, on=lambda p: hangs(r, b, j, p, now))
        if s.pop('landed', False):
            if way['how'] == 'climb':
                j['step'] = 'take' if not j['has'] else 'off'
            else:
                j['step'] = 'home' if j['has'] else 'go'
                j['tries'] += not j['has']
        return s
    if j['step'] == 'take':
        if not j['has']:
            if yours(r, j) or not all_set(r):
                s = H.walk(b, me, way.get('at') or way['to'], now, near=1.5)
                j['there'] = bool(s.get('there'))
                return s
            j['there'] = True
            spot = way.get('at') or way['to']
            if 'hold_t' not in j and d2(me, spot) > 0.7 and math.dist((me[0], me[1], me[2] + 1.0), j['at']) > 1.3:
                return H.walk(b, me, spot, now, near=0.5)
            t = now - j.setdefault('hold_t', now)                               # (it stands beside it, looks at it and holds Square, as you do)
            if t > AGAIN_S:
                again(r, b.i, j)
                return {'yaw': b.yaw, 'pitch': 0.0, 'speed': 0.0}
            if t < 0.2 or not beside_it(r, b, j, me, now):
                far = max(0.4, d2(me, j['at']))
                return {'yaw': math.atan2(j['at'][1] - me[1], j['at'][0] - me[0]), 'pitch': -math.atan2(j['at'][2] + 0.2 - (me[2] + r.B.eye_h()), far), 'speed': 0.0, **H.presses(j, now)}
        j['step'] = 'off' if way.get('off') else 'home'
    if j['step'] == 'off':                                         # (down from the pillar)
        s = H.fly(b, me, way['off'], now)
        if s.pop('landed', False):
            j['step'] = 'home'
        return s
    if j['step'] == 'home':
        if b.i not in H.air and barred(r, b.i, me, j['goal']):
            H.at.pop(b.i, None)                                    # (it waits there on purpose: not caught)
        s = H.walk(b, me, j['goal'], now, near=0.7)
        wall = b.i not in H.air and barred(r, b.i, me, j['goal'])
        if wall:                                                   # (a step back from it: nobody carries anything through)
            near = barred(r, b.i, me, j['goal'], 5.0)
            return {'yaw': s['yaw'], 'pitch': 0.0, 'speed': 0.5 if not near else 0.0, 'dir': s.get('dir', s['yaw'])}
        f = b.i not in H.air and not s.get('there') and thrower(r, b.i, me, j, now)
        if f:                                                      # (out of his reach until whoever goes with him has him)
            j.setdefault('waits', now)
            H.at.pop(b.i, None)
            back = d2(me, f) < THROW_M + 1.0 and way_back(r, me, f)
            yaw = math.atan2(f[1] - me[1], f[0] - me[0])
            return {'yaw': yaw, 'pitch': 0.0, 'speed': 1.0 if back else 0.0, 'dir': math.atan2(back[1] - me[1], back[0] - me[0]) if back else yaw}
        if s.get('there'):
            j['step'] = 'down'
        return s
    at = place(r, j['use']) if j['use'] else None
    if at is None:
        return {'yaw': b.yaw, 'pitch': 0.0, 'speed': 0.0}
    if d2(me, j['goal']) > 2.0:
        j['step'] = 'home'
    look = {'yaw': math.atan2(at[1] - me[1], at[0] - me[0]), 'pitch': -math.atan2(at[2] + 1.0 - (me[2] + r.B.eye_h()), max(0.5, d2(at, me))), 'speed': 0.0}
    if j['step'] == 'wait':                                        # (it has used it: a moment for the raid to take it; then once more)
        if now - j['used'] > 2.0:
            j['step'] = 'down'
        return look
    if not ready(r, b.i, j, now):
        j.pop('press', None)
        return look
    look['use'] = True
    if now - j.setdefault('press', now) >= USE_S:
        j.pop('press')
        j.update(step='wait', used=now)
        uses = r.keep.setdefault('uses', [])
        uses.append([r.B.clock(), b.i, j['use']])
        del uses[:-8]
        r.say(f"raid: bot {b.i} puts it down")
    return look


def yours(r, j):
    """Is it left to you? You are near it, and it has not been out for long."""
    return r.you is not None and d2(r.you, j['at']) < YOURS_M and (r.up(j['name']) or {}).get('up_s', 99.0) < YOURS_S + 2.0 and r.now - j['t'] < YOURS_S


def ready(r, i, j, now):
    """May it put its Relic down? With one in place there are five seconds for the other: so both are there first, or it is already five, or late."""
    m = r.mem
    keys = m.get('keys') or []
    other = next((n for n in keys if n != j['name']), None)
    if m.get('both') and other is None:                            # (the other one is in)
        return True
    left = clock(r, j['name'])
    if left is not None and left < HURRY_S:
        return True
    if other is None:
        return False
    who, at = holder(r, other), place(r, j['use'])
    if who is None:
        m.pop('met', None)
        return False
    p = r.you if who == 0 else r.pose.get(who)
    if p is None or d2(p, at) > (3.6 if who else 5.0):
        m.pop('met', None)
        return False
    met = m.setdefault('met', now)
    return now - met > (0.4 if who else 7.0)                       # (with you it waits for you to go first; not for ever)


# ---- 1: the Hall of Souls -------------------------------------------------------------------------------------------------------------
def hall_posts(r):
    """Where they stand in the Hall: at the statue with a Relic; and to look after the left way, the right way, the steps."""
    p = r.keep.get('hall')
    if p is None:
        o = r.obj
        end = [o['epiphany_statue_lock[%d].o_receptacle_end' % i] for i in range(6)]
        wall, l0, r0 = o[STATUE_WALL], o[START_WALL % 0], o[START_WALL % 1]
        inner = tuple(sum(q[k] for q in end) / 6 for k in range(3))
        on = lambda a, b, m: tuple(a[k] + (b[k] - a[k]) * m / (math.dist(a, b) or 1.0) for k in range(3))
        # (outside: where the walls that rise at a Relic's taking leave it on the side of the one who brings it)
        p = r.keep['hall'] = {'left': r.floor(on(l0, o[KEY % (2, 0)], 7.0), 6.0), 'right': r.floor(on(r0, o[KEY % (1, 3)], 7.0), 6.0),
                              'steps': r.floor(on(wall, inner, min(7.0, d2(inner, wall))), 6.0), 'inner': inner, 'portal': o['gateway.o_core_gateway'],
                              'before': r.on_floor(on(inner, o['gateway.o_core_gateway'], 8.0), 5.0, True) or inner}
    return p


def goals(r, i, n):
    """Where the two stand to put their Relics into statue i: side by side, on the side of the steps they come from."""
    at, wall = r.obj[USE % (i, n)], r.obj[STATUE_WALL]
    k = d2(at, wall) or 1.0
    u = ((wall[0] - at[0]) / k, (wall[1] - at[1]) / k)
    s = -1.0 if n == 0 else 1.0
    return r.on_floor((at[0] + 1.3 * u[0] - 0.8 * s * u[1], at[1] + 1.3 * u[1] + 0.8 * s * u[0], at[2]), 3.0) or tuple(at)


def all_set(r):
    """Nothing happens at a statue before its first Relic is taken: the clock stands and no Taken come. So whoever takes it waits until everybody has his place;
    not for ever, and not once you have taken one."""
    m = r.mem
    if m.get('begun') or r.now - m.get('out_t', r.now) > SET_S:
        return True
    F = m.get('fetch') or {}
    if not m.get('both') or not F or any(not j.get('there') for j in F.values() if not j.get('later')):
        return False
    return all(d2(r.pose[i], at) < 9.0 for i, at in (m.get('places') or {}).items() if i in r.pose)


def foes_near(r, i, reach=45.0):
    """The Taken this bot sees now that are near enough to matter."""
    b = next((b for b in r.live if b.i == i), None)
    me = r.pose[i]
    return [e for k, e, n in r.enemies(lambda n: 'visage' not in n) if math.dist(e['pos'], me[:3]) < reach and b is not None and (b.los_seen.get(k) or (0,))[0]]


def pressed(r, i):
    """Is this a fight for everything it has (heavy, super)? Two of the Taken's soldiers near it, or one of their captains."""
    near = [r.name_of(e) for e in foes_near(r, i, 45.0)]
    return len(near) >= 2 or any('defenders' in n or 'anchors' in n for n in near)


def side_at(r, p):
    """Which part of the Hall a place is in: 'steps' (round the statues), 'left', 'right' (from there to the Relics on that side)."""
    if d2(p, hall_posts(r)['inner']) < 26.0:
        return 'steps'
    return SIDE[0 if d2(p, r.obj[START_WALL % 0]) < d2(p, r.obj[START_WALL % 1]) else 1]


def taken_by_part(r):
    """The Taken that stand in each part of the Hall (not those who walk about between two statues)."""
    foes = {'steps': [], 'left': [], 'right': []}
    for k, e, n in r.enemies(lambda n: 'visage' not in n and 'ambient' not in n):
        foes[side_at(r, e['pos'])].append((e, n))
    return foes


def weight(foes):
    return sum(2.0 if 'defenders' in n else 1.0 for _, n in foes)


def spread(r, rest, base, foes):
    """Who goes where: first what has to be held (base, in this order), then the others where most of the Taken are to each of them. {bot: part}; everybody stays
    where he is unless he is wanted more elsewhere."""
    P = hall_posts(r)
    was, got, n = r.mem.setdefault('part', {}), {}, {k: 0 for k in foes}
    for k in base:
        free = [q for q in rest if q not in got]
        if not free:
            break
        q = min(free, key=lambda q: (was.get(q) != k, d2(r.pose[q], P[k])))
        got[q] = k
        n[k] += 1
    for q in sorted(q for q in rest if q not in got):
        k = max(foes, key=lambda k: (weight(foes[k]) + (0.4 if k == 'steps' else 0.0)) / (n[k] + 0.7) * (1.4 if was.get(q) == k else 1.0))
        got[q] = k
        n[k] += 1
    r.mem['part'] = dict(got)
    return got


def clear_out(r, i, at, why, foes, rad=6.0):
    """It clears a part of the raid: it fights where it sees somebody, goes where it will see the nearest one, and keeps its post when nobody is left."""
    k = r.mem.setdefault('stand', {})
    if foes_near(r, i, 45.0):
        if i not in k or d2(k[i], r.pose[i]) > 9.0:
            k[i] = tuple(r.pose[i][:3])
        return guard(r, i, k[i], why, 7.0)
    k.pop(i, None)
    p = crota_.approach(r, i, min((e['pos'] for e, _ in foes), key=lambda q: math.dist(q, r.pose[i][:3])), 14.0) if foes else None
    return guard(r, i, p, why, 2.0, run=True) if p is not None else guard(r, i, at, why, rad)


def way_home(r, name):
    """Metres from where a Relic is taken (where one comes down with it) to the statues."""
    w = ((r.places_.get('extra') or {}).get('leaps') or {}).get(name) or {}
    at = (w.get('off') or {}).get('to') or (w.get('to') if w.get('how') == 'leap' else None) or w.get('at') or w.get('to') or place(r, name)
    return r.way(tuple(at), hall_posts(r)['steps'])


def may_go(r, q, j, side):
    """The second one takes his Relic once the way is free: the walls down, nobody near who shoots at him; or when there is no more time to wait."""
    if not r.mem.get('begun'):
        return False
    left = clock(r, j['name'])
    need = r.way(r.pose[q], tuple(j['way'].get('from') or j['way']['at'])) / 6.0 + way_home(r, j['name']) / 6.0 + 3.0 + (HANG_S if j['way']['how'] == 'leap' else STANDS_S)
    if left is not None and left < need + 5.0:
        return True
    if r.now - r.mem.get('begun_t', r.now) < 7.0:                   # (the walls and the Taken are not there yet)
        return False
    return not any(n.endswith(f'[{side}]') for n in walls(r)) and not foes_near(r, q, 38.0) and not taken_by_part(r)[SIDE[side]]


def hall(r):
    """The Hall of Souls: one Relic from each side, both put down together; the others keep the ways and the steps clear."""
    m, P = r.mem, hall_posts(r)
    if through(r, r.you):                                          # (you are through the Portal)
        m.pop('fetch', None)
        return r.with_you(6.0)
    if r.up('teleporter_source') or m.get('portal'):
        m['portal'] = True
        return to_the_portal(r, P)
    i = statue(r)
    if i is not None and i != m.get('statue') or m.get('gone') and i is not None:
        for q in list(m.get('fetch') or {}):
            dropped(r, q)
        m.pop('met', None)
        m.update(statue=i, both=False, begun=False, gone=False, out_t=r.now, lost={}, lead=None)
    m['gone'] = i is None
    keys = m['keys'] = [KEY % (i, k) for k in range(4) if r.up(KEY % (i, k)) and place(r, KEY % (i, k))] if i is not None else []
    m['both'] = m.get('both') or len(keys) == 2
    if not m.get('begun') and (walls(r) or any(holder(r, n) is not None for n in keys)):
        m.update(begun=True, begun_t=r.now)
    F, can, side_of = m.setdefault('fetch', {}), {b.i for b in r.free()}, lambda n: int(n[-2]) % 2
    for q, j in list(F.items()):
        if j['name'] not in keys or q not in r.pose or holder(r, j['name']) not in (None, q):
            dropped(r, q)
    runner, first = m.setdefault('runner', {}), (i if i is not None else m.get('statue', 0)) == 0 and not (keys == [] and m.get('statue') == 0)
    for name in keys:
        who, side = holder(r, name), side_of(name)
        if who == 0 or any(j['name'] == name for j in F.values()):
            continue
        if who:
            if who in can:
                bring(r, who, name, goals(r, i, side), USE % (i, side), has=True)
            continue
        free = can - set(F)
        if not free:
            break
        q = runner.get(side)
        if q not in free or any(q == x for s, x in runner.items() if s != side):
            others = {x for s, x in runner.items() if s != side}
            q = min(free, key=lambda x: r.way(r.pose[x], P[SIDE[side]]) + (60.0 if x in others else 0.0))
        runner[side] = q
        bring(r, q, name, goals(r, i, side), USE % (i, side))
    foes = taken_by_part(r)
    # The one with the shorter way home takes his first, and that wakes the Taken; the other one keeps his own side clear until he can go. (At the first statue
    # nobody but the guards of the steps comes: both at once.)
    if len(keys) == 2 and not first and m.get('lead') not in keys:
        m['lead'] = min(keys, key=lambda n: way_home(r, n))
    for q, j in F.items():
        side = side_of(j['name'])
        other = next((n for n in keys if n != j['name']), None)
        if first or j['has'] or q in r.hands.air:
            j['later'] = False
        elif not m.get('begun'):                                    # (which of the two goes first is known once both are out)
            j['later'] = bool(m['both'] and other and m.get('lead') != j['name'] and holder(r, other) != 0)
        elif j.get('later') is None or j['tries'] > j.get('tried', 0):
            j['later'], j['tried'] = True, j['tries']               # (one that was lost, or a new one who takes over: the way first)
        if j['later'] and not may_go(r, q, j, side):
            wall = next((n for n in walls(r) if n.endswith(f'[{side}]') and d2(r.obj[n], r.pose[q]) < 45.0), None)
            if wall and not foes_near(r, q, 16.0):
                shoot_wall(r, q, wall, walls(r)[wall], 'the wall on the way home')
            else:
                clear_out(r, q, P[SIDE[side]], f'keeps the way on the {SIDE[side]} clear, then the Relic', foes[SIDE[side]] if m.get('begun') else ())
        else:
            j['later'] = False
            r.order(q, 'carry', at=j['goal'], put=False, own=True, why=('brings' if j['has'] else 'goes for') + f' the Relic on the {SIDE[side]}')
    if not keys:                                                    # (between two statues: the two are where their next one will be near)
        for side, q in runner.items():
            if q in {b.i for b in r.free()}:
                guard(r, q, P[SIDE[side]], f'waits for the next Relic on the {SIDE[side]}', 5.0)
    paired = {} if first else pairs(r, F, keys, side_of)
    rest = [b.i for b in r.free()]
    lead_side = side_of(m['lead']) if m.get('lead') in keys else None
    bearer = next((q for q, j in F.items() if j['name'] == m.get('lead')), None) if lead_side is not None else None
    if bearer is None and lead_side is not None and holder(r, m['lead']) == 0:
        bearer = 0
    his = (r.you if bearer == 0 else r.pose.get(bearer)) if bearer is not None else None
    with_him = [SIDE[lead_side]] if his is not None and lead_side not in paired and (not m.get('begun') or side_at(r, his) != 'steps') else []
    hold = ['steps', 'steps'] if not m.get('begun') or r.now - m['begun_t'] < 9.0 or weight(foes['steps']) > 3.0 else ['steps'] if foes['steps'] else []
    got = {q: 'steps' for q in rest} if first else spread(r, rest, with_him + hold, foes)
    m['places'] = {**{q: P[p] for q, p in got.items()}, **{q: at for q, at in paired.values()}}
    fights_hall(r, got, his, with_him, foes)
    for q, o in r.new.items():
        if o['job'] == 'guard' and m.get('begun') and pressed(r, q):
            o['burst'] = True


def through(r, p):
    """Is this on the other side of the Portal? (What lies behind it is hundreds of metres from the Hall.)"""
    return p is not None and d2(p, hall_posts(r)['inner']) > AWAY_M


def pairs(r, F, keys, side_of):
    """Whoever goes for a Relic has somebody with
    him, out and home again. {side: (who goes along, where he is wanted)}."""
    m, P, up = r.mem, hall_posts(r), walls(r)
    was, out, who = m.setdefault('mates', {}), {}, {side_of(j['name']): q for q, j in F.items()}
    who.update({side_of(n): 0 for n in keys if holder(r, n) == 0})
    lead = side_of(m['lead']) if m.get('lead') in keys else None
    for side in sorted(who, key=lambda s: (s != lead, s)):
        q, j = who[side], F.get(who[side])
        his = r.you if q == 0 else r.pose.get(q)
        if his is None or r.sunk(his) or side_at(r, his) == 'steps' and (q == 0 or j['has']):      # (home with it: whoever went along is wanted at the steps now)
            continue
        free = [b.i for b in r.free()]
        if not free:
            break
        x = was.get(side)
        if x not in free:
            x = min([f for f in free if f != was.get(1 - side)] or free, key=lambda f: r.way(r.pose[f], his))
        was[side], at = x, tuple(his[:3])
        off = j and j['way']['how'] != 'walk' and tuple(j['way']['from'])           # (where he leaps off: nobody goes after him over the edge)
        if off and (q in r.hands.air or d2(his, off) < 6.0 or j['has'] and r.way(his, P['steps']) > r.way(off, P['steps']) - 2.0):
            at = off
        out[side] = (x, at)
        wall = next((n for n in up if n.endswith(f'[{side}]') and d2(r.obj[n], r.pose[x]) < 45.0), None)
        if wall and m.get('begun') and (r.now - m.get('begun_t', -99.0) < 9.0 or not foes_near(r, x, 12.0)):
            shoot_wall(r, x, wall, up[wall], 'the wall on the way home')
        else:
            guard(r, x, at, 'goes with ' + ('you' if q == 0 else 'the one who brings it' if j['has'] else 'the one who fetches it'), 5.0)
    return out


def fights_hall(r, got, his, with_him, foes):
    """Those who carry nothing: the walls first, then the Taken."""
    m, P, up = r.mem, hall_posts(r), walls(r)
    if not m.get('begun'):
        foes = {k: () for k in foes}
    for q in got:
        post = got.get(q, 'steps')
        near = foes_near(r, q, 40.0)
        if post == 'steps':
            wall = STATUE_WALL if STATUE_WALL in up else None
            if wall and (not near or beyond(r.pose[q], up[wall]) != beyond(P['inner'], up[wall])):
                shoot_wall(r, q, wall, up[wall], 'the wall before the statues')
            else:
                clear_out(r, q, P['steps'], 'holds the steps', foes['steps'], 7.0)
            continue
        mine = with_him and post == with_him[0]
        wall = next((n for n in up if n.endswith(f'[{SIDE.index(post)}]') and d2(r.obj[n], r.pose[q]) < 45.0), None)
        if wall and (r.now - m.get('begun_t', -99.0) < 9.0 or not foes_near(r, q, 12.0)):      # (the wall first: with it down the Relic is on its way home)
            shoot_wall(r, q, wall, up[wall], 'the wall on the way home')
        elif mine and m.get('begun') and his is not None and d2(his, P[post]) < 45.0:
            guard(r, q, his, 'goes with the one who brings it', 5.0)
        else:
            clear_out(r, q, P[post], f'keeps the way on the {post} clear', foes[post])


def to_the_portal(r, P):
    """All six statues hum: over the court to the Portal, whoever guards it first."""
    foes = r.enemies(lambda n: 'portal_defenders' in n)
    for q in list(r.mem.get('fetch') or {}):
        dropped(r, q)
    if not r.up('teleporter_source') or len(foes) > 2:
        for b in r.free():
            guard(r, b.i, P['before'], 'the Portal is open: whoever guards it first', 8.0)
        return None
    if r.you is not None and LEAD:
        return lead(r, P['portal'], 'leads you to the Portal')
    return r.with_you(6.0)


def burning(r, p):
    """Is this in the fire of the court?"""
    v = r.vol.get('tv_rob')
    return bool(v) and r.part[0] == HALL and bool(r.up('fire_floor.aod_floor_base_object')) and in_box(p, v) and p[2] < v[1][2] - 17.0


def hall_bias(r, b, o, name, e, me, d):
    if 'visage' in name:                                            # (Oryx' own shape: it does nothing and nothing hurts it)
        return None
    if 'turret' in name:
        return -26.0
    if 'defenders' in name:                                         # Centurions; the Wizards at the Portal
        return -14.0
    if 'interference' in name or 'anchors' in name:
        return -10.0 if d < 40.0 else 0.0
    return -4.0 if d < 14.0 else 6.0


# ---- what raid.py asks of a raid --------------------------------------------------------------------------------------------------------
import crota as crota_  # noqa: E402  (leading you: the same in every raid)

lead, LEAD = crota_.lead, crota_.LEAD


def steer(r, b, me, now):
    """The whole step of a bot that brings something or is in the air; None: the brain's own."""
    s = fetching(r, b, me, now)
    if s is not None:
        return s
    if b.i in r.hands.air:                                          # (its job went away while it was in the air: it lands first)
        s = r.hands.fly(b, me, None, now)
        s.pop('landed', None)
        return s
    if b.i in r.hands.jobs:
        return r.hands.work(b, me, now)
    return None


def with_you(r):
    """The parts the bots do not know yet."""
    return r.with_you(6.0)


def apart(r, a, b):
    """Is there no way from one place to the other?"""
    return r.part[0] == HALL and through(r, a) != through(r, b)


def comes_back(r, i, you):
    """Where one that fell gets up again."""
    if r.part[0] == HALL and not through(r, you) and not r.mem.get('portal'):
        return hall_posts(r)['steps']
    return you


def may_be(r, p):
    """May somebody be put there now?"""
    return not burning(r, p)


LATER = ('platforming_phase', 'control_phase', 'knight_boss_phase', 'chamber_phase', 'ogre_boss_phase', 'traps_phase', 'scepter_phase', 'oryx_boss_phase')
PARTS = {HALL: hall, **{p: with_you for p in LATER}}
BIAS = {HALL: hall_bias}
STEER = {HALL: steer}
CARRIED = {HALL}
