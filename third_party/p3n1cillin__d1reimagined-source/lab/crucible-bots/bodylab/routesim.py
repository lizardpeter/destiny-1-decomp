# SPDX-License-Identifier: GPL-2.0-or-later
"""Offline strike-route simulator: runs brain.Brain.step() for bots on a strike route against a mock
game, to catch code-path bugs and compare path-following changes while the game is not running. Like botsim.py it
is NOT a model of Destiny: the only wall is a block you describe (a polygon), the floor height is taken from your
path, and every number it prints is a property of this mock, not of the game.

  python3 routesim.py ROUTE_JSON MESH [--brain PATH] [--secs 90] [--start 352] [--phase 3] [--bots 5]
                      [--block x,y;x,y;...] [--enemy x,y,z] [--teacher] [--seed 1]

  ROUTE_JSON  {"route": [[x, y, z], ...], "jumps": [...], "sections": [...]} (bodylab/_cache, from brainsrun's route
              builder) - your recorded path; MESH: navmesh-<world>.json, or a pickle of navmesh.NavMesh (faster)
  --block     the wall polygon (default: none); bots cannot walk into it and slide along it; the mocked game rays
              (look / ahead) hit it
  --enemy     one standing enemy (a target) at x,y,z
Prints per bot: the furthest point of your path reached (by the sim's own count), when it passed --pass, seconds
spent pressed against the block, closest approach to each active laser-mesh circle, and exceptions.
Mod only: the route and mesh are made from your game; keep them local.
"""
import argparse, importlib.util, json, math, os, pickle, random, struct, sys, time, types

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
ap = argparse.ArgumentParser()
ap.add_argument('route'); ap.add_argument('mesh')
ap.add_argument('--brain', default=os.path.join(HERE, 'brain.py'))
ap.add_argument('--secs', type=float, default=90.0); ap.add_argument('--start', type=int, default=0)
ap.add_argument('--phase', type=int, default=3); ap.add_argument('--bots', type=int, default=5)
ap.add_argument('--block', default=''); ap.add_argument('--enemy', default='')
ap.add_argument('--teacher', action='store_true'); ap.add_argument('--seed', type=int, default=1)
ap.add_argument('--pass', dest='pass_k', type=int, default=-1)
ap.add_argument('--map', default='')
A = ap.parse_args()
random.seed(A.seed)

import navmesh, actions, firetest, goto      # noqa: E402
spec = importlib.util.spec_from_file_location('brain', A.brain)
brain = importlib.util.module_from_spec(spec); sys.modules['brain'] = brain; spec.loader.exec_module(brain)

R = json.load(open(A.route))
brain.STRIKE_ROUTE[:] = [tuple(p) for p in R['route']]
brain.ROUTE_JUMPS.clear(); brain.ROUTE_JUMPS.update(R.get('jumps', []))
brain.ROUTE_SECTIONS[:] = R.get('sections', [])
brain.FOLLOW = True; brain.PVE = True; brain.PVE_ONLY = True; brain.MAP_KEY = A.map
brain.ROUTE_PROG[0] = A.start
if A.mesh.endswith('.json'):
    nav = brain.GameNav(A.mesh)
else:
    mesh = pickle.load(open(A.mesh, 'rb'))
    nav = brain.GameNav.__new__(brain.GameNav); nav.nm = mesh; nav.NoRoute = navmesh.NoRoute; nav.c = mesh.polys
brain.NAV = nav
brain.current_phase = lambda: A.phase
brain.script_waiting = lambda: False
brain.script_use_waiting = lambda: False
RT = brain.STRIKE_ROUTE
BLOCK = [tuple(float(v) for v in p.split(',')) for p in A.block.split(';')] if A.block else []
DT = 1 / 25.0
NOW = [1000.0]


def inside(x, y, poly=BLOCK):
    if not poly:
        return False
    c = False
    for k in range(len(poly)):
        (x1, y1), (x2, y2) = poly[k], poly[k - 1]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c


def seg_hit(a, b, poly=BLOCK):
    """fraction along a->b where the 2D segment first enters the polygon, or None."""
    if not poly:
        return None
    best = None
    for k in range(len(poly)):
        (x1, y1), (x2, y2) = poly[k - 1], poly[k]
        dx, dy = b[0] - a[0], b[1] - a[1]
        ex, ey = x2 - x1, y2 - y1
        den = dx * ey - dy * ex
        if abs(den) < 1e-9:
            continue
        t = ((x1 - a[0]) * ey - (y1 - a[1]) * ex) / den
        u = ((x1 - a[0]) * dy - (y1 - a[1]) * dx) / den
        if 0 <= t <= 1 and 0 <= u <= 1 and (best is None or t < best):
            best = t
    return best


def edge_dist(x, y, poly=BLOCK):
    best = 1e9
    for k in range(len(poly)):
        (x1, y1), (x2, y2) = poly[k - 1], poly[k]
        ex, ey = x2 - x1, y2 - y1
        L = ex * ex + ey * ey or 1e-9
        t = max(0.0, min(1.0, ((x - x1) * ex + (y - y1) * ey) / L))
        best = min(best, math.hypot(x - (x1 + t * ex), y - (y1 + t * ey)))
    return best


def ground_z(x, y, z):
    """the floor height: that of the nearest point of your path (in xy; of the nearest two floors there, the one
    nearer the current height)"""
    near = sorted(range(len(RT)), key=lambda q: (RT[q][0] - x) ** 2 + (RT[q][1] - y) ** 2)[:6]
    return min((RT[q][2] for q in near), key=lambda zz: abs(zz - z))


class P:
    def __init__(self, i, pos):
        self.i, self.pos = i, list(pos)
        self.look, self.yaw, self.action, self.dead_until = [1.0, 0.0, 0.0], 0.0, {}, None
        self.pressed, self.best_k, self.pass_t = 0.0, A.start, None


s0 = RT[A.start]
W = {0: P(0, (s0[0] + 1.0, s0[1] + 1.0, s0[2]))}
BOTS = list(range(1, A.bots + 1))
for i in BOTS:
    a_ = 2 * math.pi * i / max(1, A.bots)
    W[i] = P(i, (s0[0] + 2.0 * math.cos(a_), s0[1] + 2.0 * math.sin(a_), s0[2]))

game = types.SimpleNamespace(p=types.SimpleNamespace(read=lambda a, n: bytes(n), u=lambda a, f: 0, write=lambda a, d: None),
                             base=0, g={})
actions.pose = lambda g, i: None if (i not in W or W[i].dead_until) else (list(W[i].pos), [0, 0, 0, 1])
actions.unit_record = lambda g, i: (0, 0x100 + i)
goto._object = lambda p, base, h: h * 0x10000
firetest.held_weapon = lambda g, i: (0x200 + i) * 0x10000
firetest.held_handle = lambda g, i: 0x77
brain.body_object = lambda g, i: (0x300 + i) * 0x10000
brain.match_report = lambda *a, **k: None
RAYS = {'q': None}


class Act:
    ray_data = 1

    def set(self, i, over):
        W[i].action = dict(over)

    def action(self, i):
        return bytes(0xE0)

    def ray_request(self, rays, *a, **k):
        RAYS['q'] = list(rays)
        return 1

    def ray_poll(self, n, t0):
        out = []
        for r in (RAYS['q'] or [])[:n]:
            a, b = r[0], r[1]
            if abs(a[0] - b[0]) + abs(a[1] - b[1]) < 1e-6:          # a down ray: floor
                fz = ground_z(a[0], a[1], a[2])
                f = (a[2] - fz) / max(1e-6, a[2] - b[2])
                out.append((True, (a[0], a[1], fz), None, max(0.0, min(1.0, f)), 0))
                continue
            t = seg_hit(a, b)
            if t is None:
                out.append((False, None, None, 1.0, 0))
            else:
                out.append((True, (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2]), None, t, 0x51))
        RAYS['q'] = None
        return out

    def ray_ignore(self, *a):
        return 0xFFFFFF

    def ray_results(self, n, t0, timeout=0.3):
        return self.ray_poll(n, t0)


act = Act()
mem = {}
bots = [brain.Brain(game, i, act, mem.setdefault(str(i), {})) for i in BOTS]
brain.BRAINS[:] = bots; brain.BOT_ORDER[:] = BOTS
brain.WAIM = mem.setdefault('_waim', {}); brain.KNIFE = mem.setdefault('_knife', {'cd': 30.0})
brain.WRANGE = mem.setdefault('_wrange', {}); brain.JUMPS = mem.setdefault('_jumps', {})
if A.enemy:
    ex = [float(v) for v in A.enemy.split(',')]
    brain.ENEMIES[('e', 1)] = {'pos': ex, 'pos_t': NOW[0], 'vel': (0.0, 0.0, 0.0), 'seen': NOW[0], 'type': 'Dreg', 'th': 1}
LOG = {'exceptions': {}}
_real_time = time.time
time.time = lambda: NOW[0]
brain.RUN_T0[0] = NOW[0]
T = None
if A.teacher and hasattr(brain, 'TEACHER'):
    import teacher as _t
    T = _t.Teacher(brain, lambda m: print(f'{NOW[0] - 1000.0:6.1f} {m}'), log_dir=os.path.join(HERE, '_cache'))

    def _pb(b, spot):
        W[b.i].pos = [spot[0], spot[1], spot[2]]
        return True
    T.putback = _pb
    brain.TEACHER = T
haz_min = {}


def move(p, fwd, strafe, sprint, jump):
    sp = 7.5 if sprint and fwd > 0.5 else 5.0
    fx, fy = math.cos(p.yaw), math.sin(p.yaw)
    lx, ly = -fy, fx
    vx, vy = (fx * fwd + lx * strafe) * sp * DT, (fy * fwd + ly * strafe) * sp * DT
    nx, ny = p.pos[0] + vx, p.pos[1] + vy
    if inside(nx, ny):
        # slide along the nearest edge
        best = None
        for k in range(len(BLOCK)):
            (x1, y1), (x2, y2) = BLOCK[k - 1], BLOCK[k]
            ex, ey = x2 - x1, y2 - y1
            L = math.hypot(ex, ey) or 1e-9
            ex, ey = ex / L, ey / L
            d = edge_dist(p.pos[0], p.pos[1], [BLOCK[k - 1], BLOCK[k]])
            if best is None or d < best[0]:
                best = (d, ex, ey)
        _, ex, ey = best
        dot = vx * ex + vy * ey
        sx, sy = p.pos[0] + dot * ex, p.pos[1] + dot * ey
        if not inside(sx, sy):
            nx, ny = sx, sy
        else:
            nx, ny = p.pos[0], p.pos[1]
        if math.hypot(fwd, strafe) > 0.5:
            p.pressed += DT
    p.pos[0], p.pos[1] = nx, ny
    p.pos[2] = ground_z(nx, ny, p.pos[2])


steps = int(A.secs / DT)
for st_k in range(steps):
    now = NOW[0]
    poses = {i: (None if q.dead_until else list(q.pos)) for i, q in W.items()}
    brain.POSES.clear(); brain.POSES.update(poses)
    for b in bots:
        for eid in brain.ENEMIES:
            e = brain.ENEMIES[eid]
            vis = seg_hit(W[b.i].pos, e['pos']) is None
            b.los_seen[eid] = (1 if vis else 0, now)
    try:
        brain.ray_tick(act, bots, dict(brain.POSES), now)
    except Exception as e:  # noqa: BLE001
        k = f'ray_tick {type(e).__name__}: {e}'; LOG['exceptions'][k] = LOG['exceptions'].get(k, 0) + 1
    if T is not None:
        try:
            T.tick(bots, dict(brain.POSES), now)
        except Exception as e:  # noqa: BLE001
            k = f'teacher {type(e).__name__}: {e}'; LOG['exceptions'][k] = LOG['exceptions'].get(k, 0) + 1
    for b in bots:
        p = W[b.i]
        try:
            b.step(now)
        except Exception as e:  # noqa: BLE001
            k = f'{type(e).__name__}: {e}'; LOG['exceptions'][k] = LOG['exceptions'].get(k, 0) + 1
            if os.environ.get('SIM_TB') and LOG['exceptions'][k] == 1:
                import traceback; traceback.print_exc()
            continue
        a = p.action
        if os.environ.get('SIM_TRACE') == str(b.i) and st_k % int(os.environ.get("SIM_EVERY", "12")) == 0:
            print(f'  t {now - 1000.0:5.1f} bot {b.i} at {[round(v, 1) for v in p.pos[:2]]} state {b.state} rk {getattr(b, "rk", None)} '
                  f'goal {[round(v, 1) for v in (getattr(b, "nav_path", None) or [[0, 0]])[0][:2]]} direct {getattr(b, "route_direct", None)} '
                  f'hold {getattr(b, "route_hold", None)} move ({a.get(0x20, 0):+.2f},{a.get(0x24, 0):+.2f}) yaw {a.get(0x08, 0):+.2f} '
                  f'unstick {now < getattr(b, "unstick_until", 0)} teacher {getattr(b, "teacher_goal", None) is not None}')
        p.yaw = a.get(0x08, p.yaw)
        flags = a.get(0x04, 0)
        move(p, a.get(0x20, 0.0), a.get(0x24, 0.0), a.get(0x38, 0) & 1, bool(flags & brain.JUMP))
        # the sim's own count of progress: the furthest point within 3 m, at most 6 points on per step
        for q in range(min(len(RT) - 1, p.best_k + 6), p.best_k, -1):
            if math.dist(p.pos[:2], RT[q][:2]) < 3.0:
                p.best_k = q
                break
        if p.pass_t is None and p.best_k >= A.pass_k:
            p.pass_t = now - 1000.0
        for hx, hy, r in (brain.HAZARDS.get(A.map, []) if A.phase in brain.HAZARD_PHASES else []):
            d = math.hypot(p.pos[0] - hx, p.pos[1] - hy) - r
            haz_min[b.i] = min(haz_min.get(b.i, 99.0), d)
    NOW[0] += DT
time.time = _real_time
print(f'brain {os.path.basename(A.brain)}: {A.secs:.0f} s, start point {A.start}, phase {A.phase}, block {len(BLOCK)} corners')
for b in bots:
    p = W[b.i]
    print(f'  bot {b.i}: furthest point {p.best_k}, passed {A.pass_k} at '
          f'{"never" if p.pass_t is None else f"{p.pass_t:.1f} s"}, pressed against the block {p.pressed:.1f} s, '
          f'state {b.state}, its own place {getattr(b, "rk", None)}, at {[round(v, 1) for v in p.pos]}'
          + (f', closest to a laser circle {haz_min[b.i]:+.1f} m' if b.i in haz_min else ''))
print('exceptions:', LOG['exceptions'] or 'none')
keys = ['route_advance', 'route_bends', 'route_walls', 'route_rejoin', 'route_leash', 'route_relocs', 'route_yield',
        'nav_noroute', 'hazard_guard', 'hazard_clamps', 'stuck', 'wall_hugs', 'route_hidden_skip']
print('counters:', {k: brain.SC.get(k) for k in list(keys) + ['travel_sprint_steps', 'face_path_steps', 'unstick_on_path', 'wall_escapes', 'hunt_on_path'] if brain.SC.get(k)})
print('rays:', {k: v for k, v in brain.RAY_STATS.items() if k.startswith('look')})
if T is not None:
    for l in T.report():
        print(' ', l)
