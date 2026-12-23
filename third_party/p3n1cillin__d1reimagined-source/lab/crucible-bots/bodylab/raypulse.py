# SPDX-License-Identifier: GPL-2.0-or-later
"""16 Dec 11:45 (B16a). key=<map key> also records the changing columns in floorlinks.json[key]['moving_cols']
([x, y, lowest, highest upper surface]); FloorNav keeps bots off floor cells there (B16a 11:05).
: time series of down rays over a small square, to see a moving floor (hits that come and go).
    raypulse.py cx=-3 cy=36 half=8 step=1 ztop=-4 zbot=-14 secs=60 hz=4
Each sample: one down ray per grid point (<=64 per batch). Logs per point: share of samples with a hit, the hit
heights seen, and for points that change, the on/off timeline; then a period estimate from the autocorrelation of
the total hit count. Writes raypulse.txt and raypulse-series.json (lab output, not repository material)."""
import json, math, os, struct, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(os.path.dirname(HERE), 'lab')); sys.path.insert(0, os.path.join(os.path.dirname(HERE), 'director'))
import lab, actions  # noqa: E402
O = dict(a.split('=', 1) for a in sys.argv[1:] if '=' in a)
CX, CY, HALF, STEP = float(O.get('cx', -3)), float(O.get('cy', 36)), float(O.get('half', 8)), float(O.get('step', 1))
ZT, ZB, SECS, HZ = float(O.get('ztop', -4)), float(O.get('zbot', -14)), float(O.get('secs', 60)), float(O.get('hz', 4))
LOG = open(os.path.join(HERE, 'raypulse.txt'), 'a')
def say(m):
    line = f'{time.strftime("%H:%M:%S")} {m}'; print(line, flush=True); LOG.write(line + '\n'); LOG.flush()
n = int(2 * HALF / STEP) + 1
pts = [(round(CX - HALF + i * STEP, 2), round(CY - HALF + j * STEP, 2)) for i in range(n) for j in range(n)]
say(f'raypulse at ({CX}, {CY}) half {HALF} step {STEP}: {len(pts)} points, z {ZT} -> {ZB}, {SECS} s at {HZ} Hz')
g = lab.Game(); a = actions.Actions(g, [1]); a.off(); a.install()
series = []          # (t, {pt: (z, piece) or None})
try:
    time.sleep(0.3); t_start = time.time()
    while time.time() - t_start < SECS:
        t1, out = time.time(), {}
        for i in range(0, len(pts), 64):
            ch = pts[i:i + 64]
            t0 = a.ray_request([((x, y, ZT), (x, y, ZB)) for x, y in ch])
            r = a.ray_results(len(ch), t0, timeout=1.0)
            if r is None:
                out = None; break
            raw = a.p.read(a.ray_data + 0x1000, len(ch) * 0x60)
            for k, (q, (hit, pt, nm, fr, col)) in enumerate(zip(ch, r)):
                out[q] = (round(pt[2], 2), struct.unpack_from('<I', raw, k * 0x60 + 0x4C)[0]) if hit else None
        if out is not None:
            series.append((round(t1 - t_start, 2), out))
        time.sleep(max(0.0, 1.0 / HZ - (time.time() - t1)))
finally:
    a.uninstall()
if len(series) < 4:
    say(f'only {len(series)} samples - no result'); sys.exit(1)
moving = []
for q in pts:
    vals = [s[1].get(q) for s in series]
    keys = [(v[0], v[1]) if v else None for v in vals]
    if len(set(keys)) > 1:
        hits = sum(1 for v in vals if v)
        moving.append((q, hits / len(vals), sorted({k for k in keys if k}, key=lambda k: k[0])[:4]))
say(f'{len(series)} samples over {series[-1][0]} s; points that changed: {len(moving)} of {len(pts)}')
for q, share, ks in moving[:40]:
    say(f'  {q}: hit {share:.0%}; surfaces {[(z, hex(p)) for z, p in ks]}')
tot = [sum(1 for v in s[1].values() if v) for s in series]
m = sum(tot) / len(tot); d = [x - m for x in tot]; var = sum(x * x for x in d) or 1
dt = series[-1][0] / (len(series) - 1)
ac = [(lag, sum(d[i] * d[i + lag] for i in range(len(d) - lag)) / var) for lag in range(2, len(d) // 2)]
peaks = [(round(l * dt, 2), round(c, 2)) for l, c in ac if c > 0.3][:5]
say(f'hit count per sample min {min(tot)} max {max(tot)}; autocorrelation > 0.3 at lags (s, r): {peaks}')
if moving:
    xs = [q[0] for q, _, _ in moving]; ys = [q[1] for q, _, _ in moving]
    say(f'changing area x {min(xs)}..{max(xs)} y {min(ys)}..{max(ys)}')
json.dump([(t, [[q[0], q[1], v[0], v[1]] for q, v in s.items() if v]) for t, s in series], open(os.path.join(HERE, 'raypulse-series.json'), 'w'))

KEY = O.get('key')
if KEY and moving:
    cols = []
    for q, share, ks in moving:
        zs = [z for s_ in series for v in [s_[1].get(q)] if v for z in [v[0]]]
        floor = min(zs)
        up = [z for z in zs if z > floor + 1.0]
        if up:
            cols.append([q[0], q[1], round(min(up), 2), round(max(up), 2)])
    fp = os.path.join(HERE, 'floorlinks.json')
    allm = json.load(open(fp))
    allm.setdefault(KEY, {})['moving_cols'] = cols
    tmp = fp + '.tmp'
    json.dump(allm, open(tmp, 'w')); os.replace(tmp, fp)
    say(f'{KEY}: {len(cols)} moving columns saved to floorlinks.json')
