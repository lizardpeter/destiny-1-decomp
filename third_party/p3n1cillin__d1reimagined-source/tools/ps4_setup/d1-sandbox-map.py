# SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""d1-sandbox-map - the mission sandbox's map of a world (build 56578), read from the user's own packages.

    d1-sandbox-map.py WORLD [WORLD ...] [--bundles DIR] [--packages DIR] [--out DIR]

Writes OUT/<world>.map.json: every row of the world's activity bundles with its places (squad spawn points and areas,
nav points, object placements) and trigger volume (box and polygon), the player spawn points of the world's bubbles and
their walk maps. The output is game data: OUT must be outside the repository.

Names and row indices come from the bundle export <bundles>/<world>.json, the bubbles from
ps4/fixtures/56578/worlds/slice-sets.tsv. export-bundles.mjs --map (gibbon, Node) says which host tag serves which row
and where each bubble's spawn points and walk-map tags are; tags are unpacked and volumes and nav points decoded as in
d1-mission-objects.py, walk maps by d1-navmesh.py, squad definitions as in lab/script-runner/tools/squadmap.py.
Trigger volumes and nav points come from the content tags d1-mission-objects.py reads plus every bundle lookup's host
tag (some bundles keep them only there). Walk maps are the tags the world's bubbles place, plus the destination
package's own (slice set unknown).
Read from the packages (offline):
  object hosts place with records after the class word 0x80800906: at the next 16-byte boundary a unit quaternion,
    then position x, y, z and a scale;
  a squad definition's spawn points (+0x30, 0x30 bytes each) hold xyz at +0 and a quaternion at +0x10, its spawn areas
    (+0x40, 0x20 bytes each) xyz and a radius;
  a trigger volume is a prism: from its key, +0xc4 the point count and +0xcc a relative pointer to the float4 points
    (their box is the corner pair at +0xa4, which d1-mission-objects.py reads).
yaw is degrees around z, 0 along +x. A row with no known place stays in the file without one.

Locations: D1_BUNDLES_DIR, D1_NAV_PACKAGES (as the tools named above), D1_NODE (default: node on PATH), D1_TIGER
(a built tiger checkout, whose gibbon and poodle read the packages; export-bundles.mjs, unpack.mjs), D1_SANDBOX_MAPS (--out, default <user data>/ProjectTiger/sandbox/maps, where the sandbox looks; unpacked
tags go to OUT/tags).
"""
import argparse
import importlib.util
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[1] / 'lab' / 'script-runner' / 'tools'))
import d1paths  # noqa: E402
import squadmap  # noqa: E402
from bundlexport import tsv  # noqa: E402

PLACEMENT, POINT_CLASS = 0x80800906, 0x80800094
TYPE_SQUAD, TYPE_OBJECT, TYPE_MONITOR, TYPE_TRIGGER, TYPE_NAV, TYPE_VOLUME = 1, 4, 0x1C, 0x1D, 0x2C, 0x3A


def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, HERE / file)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


objects = _load('d1_objects_for_sandbox', 'd1-mission-objects.py')
nav = _load('d1_navmesh_for_sandbox', 'd1-navmesh.py')


def row_key(bundle, type_id, index):
    return '0x%08x/%d/%d' % (bundle, type_id, index)


# --- tag decoding (pure) ---------------------------------------------------------------------------
def yaw(q):
    """Heading in degrees of the quaternion (x, y, z, w), or None when it is not a unit quaternion."""
    x, y, z, w = q
    if not abs(x * x + y * y + z * z + w * w - 1) < 0.01:
        return None
    return round(math.degrees(math.atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z))), 1)


def _point(p):
    return [round(v, 2) for v in p] if all(abs(v) < 1e5 for v in p) and any(p) else None


def placements(d):
    """[(position, yaw)] of an object host's placement records."""
    out = []
    for o in range(0, len(d) - 3, 4):
        if struct.unpack_from('<I', d, o)[0] != PLACEMENT:
            continue
        a = (o + 12 + 15) // 16 * 16
        if a + 32 > len(d):
            continue
        heading, p = yaw(struct.unpack_from('<4f', d, a)), _point(struct.unpack_from('<3f', d, a + 16))
        if heading is not None and p:
            out.append((p, heading))
    return out


def squad_places(d):
    """[(position, yaw or None)] of a squad definition's spawn points, then its spawn areas."""
    out = []
    for field, stride in ((0x30, 0x30), (0x40, 0x20)):
        n, first = squadmap.arr(d, field) if len(d) >= field + 16 else (0, None)
        if not first or first + n * stride > len(d):
            continue
        for k in range(n):
            o = first + stride * k
            p = _point(struct.unpack_from('<3f', d, o))
            if p:
                out.append((p, yaw(struct.unpack_from('<4f', d, o + 16)) if field == 0x30 else None))
    return out


def polygon(d, key):
    """[[x, y]] of the volume whose key is at offset `key`, or None when no point list is there."""
    if key + 0xD4 > len(d):
        return None
    n, rel = struct.unpack_from('<Qq', d, key + 0xC4)
    a = key + 0xCC + rel
    if not (3 <= n <= 4096 and 0 <= a and a + 16 + 16 * n <= len(d)):
        return None
    if struct.unpack_from('<QI', d, a) != (n, POINT_CLASS):
        return None
    pts = [struct.unpack_from('<4f', d, a + 16 + 16 * k) for k in range(n)]
    if any(p[3] != 1.0 or not _point(p[:3]) for p in pts):
        return None
    return [[round(p[0], 2), round(p[1], 2)] for p in pts]


def refs_of_type(d, type_id, known):
    """The rows of one type a host names: {(bundle, type, index)} among `known`."""
    out = set()
    for o in range(0, len(d) - 7, 4):
        bundle, t, i = struct.unpack_from('<IHH', d, o)
        if t == type_id and (bundle, t, i) in known:
            out.add((bundle, t, i))
    return out


def mesh_of(layer):
    """(flat verts, flat triangle indices) of a nav layer: each polygon as a fan, only the vertices it uses."""
    index, verts, tris = {}, [], []

    def vertex(i):
        if i not in index:
            index[i] = len(index)
            verts.extend(round(v, 1) for v in layer['verts'][i])
        return index[i]
    for p in layer['polys']:
        ids = [vertex(i) for i in p]
        for k in range(1, len(ids) - 1):
            tris.extend((ids[0], ids[k], ids[k + 1]))
    return verts, tris


# --- the map (pure) --------------------------------------------------------------------------------
def slice_set_of(slice_sets):
    """The slice set a thing loaded in these belongs to: the lowest, or None when it spans bubbles."""
    return min(slice_sets) if len({s >> 3 for s in slice_sets}) == 1 else None


def build_rows(export, keys, content, hosts, tags):
    """The map's rows. keys: d1-mission-objects collect_keys over `content` ({tag: body}); hosts: export-bundles
    --map rows [bundle, type, index, host tag, squad definition tag]; tags: {tag: body} of those."""
    rows, known = {}, set()
    loaded = {}
    for s in export['slices']:
        for b in s['bundles']:
            loaded.setdefault(b, set()).add(s['slice_set'])
    for b in export['bundles']:
        for i, r in enumerate(b['rows']):
            known.add((b['bundle'], r['typeId'], i))
            rows[row_key(b['bundle'], r['typeId'], i)] = {
                'name': r['name'], 'kind': objects.KIND.get(r['typeId'], 'type_%d' % r['typeId']), 'places': [],
                'box': None, 'volume': None, 'set': slice_set_of(loaded[b['bundle']]) if b['bundle'] in loaded else None}

    def place(row, p, heading, src):
        entry = {'p': p, 'yaw': heading, 'src': src}
        if entry not in row['places']:
            row['places'].append(entry)

    boxed = {e['box_tag'] for e in keys.values() if 'box' in e}
    polys = {}
    for t in boxed:
        for o, g, k, i, _ in objects.scan(content[t], {key[0] for key in keys}):
            if k == TYPE_VOLUME and (g, k, i) not in polys and keys[(g, k, i)].get('box_tag') == t and objects.aabb(content[t], o):
                polys[(g, k, i)] = polygon(content[t], o)
    for key, e in keys.items():
        if key not in known:
            continue
        row = rows[row_key(*key)]
        if 'box' in e:
            c, h = e['box']
            row['box'] = {'c': c, 'h': h, 'yaw': 0, 'poly': polys.get(key)}
        if e.get('nav_pos'):
            place(row, e['nav_pos'], None, 'nav')
        if key[1] == TYPE_TRIGGER and 'bound_volume' in e:
            row['volume'] = row_key(key[0], TYPE_VOLUME, e['bound_volume'])

    for bundle, type_id, index, host, squad in hosts:
        key = (bundle, type_id, index)
        if key not in known:
            continue
        row, body = rows[row_key(*key)], tags.get(host)
        if type_id == TYPE_OBJECT and body:
            for p, heading in placements(body):
                place(row, p, heading, 'object')
        elif type_id == TYPE_SQUAD and tags.get(squad):
            for p, heading in squad_places(tags[squad]):
                place(row, p, heading, 'spawn')
        elif type_id in (TYPE_MONITOR, TYPE_TRIGGER) and body and not row['volume']:
            volumes = refs_of_type(body, TYPE_VOLUME, known)
            if len(volumes) == 1:
                row['volume'] = row_key(*volumes.pop())
    return rows


def counts(rows):
    """{kind: (rows, rows with a place, a box or a bound volume)}"""
    out = {}
    for r in rows.values():
        n, m = out.get(r['kind'], (0, 0))
        out[r['kind']] = (n + 1, m + bool(r['places'] or r['box'] or r['volume']))
    return out


# --- driver ----------------------------------------------------------------------------------------
def world_bubbles(world, fixtures):
    """{static world hash: {static bubble: [slice sets]}} of a world, from slice-sets.tsv."""
    out = {}
    for r in tsv(fixtures / 'slice-sets.tsv'):
        if r['world'] == world and r['valid'] == '1':
            out.setdefault(int(r['static_world'], 16), {}).setdefault(int(r['static_bubble']), []).append(int(r['slice_set']))
    return out


class Tags:
    """Unpacked tag bodies, cached in one folder (d1-mission-objects' recipe, in larger batches)."""

    def __init__(self, cache, packages, node):
        self.cache, self.packages, self.node = cache, packages, node

    def get(self, tags):
        tags = set(tags)
        unpack(self.node, self.packages, self.cache, tags)
        have = {}
        for f in os.listdir(self.cache):
            if re.match(r'[0-9A-Fa-f]{8}_', f):
                have[int(f[:8], 16)] = self.cache / f
        return {t: have[t].read_bytes() for t in tags if t in have}


def unpack(node, packages, cache, tags):
    """Unpack the tags missing from the cache, with tools/script-host/tools/unpack.mjs."""
    cache.mkdir(parents=True, exist_ok=True)
    have = {int(f[:8], 16) for f in os.listdir(cache) if re.match(r'[0-9A-Fa-f]{8}_', f)}
    todo = sorted(set(tags) - have)
    if not todo:
        return
    r = subprocess.run([node, str(HERE.parents[1] / 'tools' / 'script-host' / 'tools' / 'unpack.mjs'), str(packages), str(cache)],
                       input=''.join('%08x\n' % t for t in todo), capture_output=True, text=True, encoding='utf-8')
    if r.returncode:
        raise SystemExit(f'd1-sandbox-map: unpack.mjs failed ({r.returncode}): {r.stderr.strip()[-400:]}')


def node_map(node, packages, static_world, bubbles, tags):
    r = subprocess.run([node, str(HERE.parents[1] / 'tools' / 'script-host' / 'tools' / 'export-bundles.mjs'), str(packages), '--map'],
                       input=json.dumps({'static_world': static_world, 'bubbles': bubbles, 'tags': tags}),
                       capture_output=True, text=True, encoding='utf-8')
    if r.returncode:
        raise SystemExit(f'd1-sandbox-map: export-bundles.mjs failed ({r.returncode}): {r.stderr.strip()[-400:]}')
    return json.loads(r.stdout)


def pkg_table(packages, pid):
    """objects.pkg_table over a split dump (folders joined as in PATH): the update's table first."""
    tables = (objects.pkg_table(folder, pid) for folder in reversed(str(packages).split(os.pathsep)))
    return next((t for t in tables if t), None)


def build_world(world, bundles, out, packages, node):
    if not re.fullmatch(r'[A-Za-z0-9_-]+', world):
        raise SystemExit(f'not a world name: {world!r}')
    with open(os.path.join(bundles, world + '.json'), encoding='utf-8') as f:
        export = json.load(f)
    fixtures = d1paths.REPO / 'ps4' / 'fixtures' / '56578' / 'worlds'
    statics = world_bubbles(world, fixtures)
    if not statics:
        raise SystemExit(f'd1-sandbox-map: {world}: not in slice-sets.tsv')
    hosts, host_tags, spawns, navs = [], set(), {}, {}
    bundle_tags = [b['tag'] for b in export['bundles'] if b['rows']]
    for static_world, bubbles in statics.items():
        got = node_map(node, packages, static_world, sorted(bubbles), bundle_tags)
        hosts, bundle_tags = hosts + got['rows'], []       # the rows once; further static worlds add bubbles only
        host_tags.update(got['content'])
        for bi, b in got['bubbles'].items():
            for s in b['spawns']:
                p = _point(s[:3])
                if p:
                    spawns.setdefault((tuple(p), yaw(s[3:])), []).extend(bubbles[int(bi)])
            for t in b['nav']:
                navs.setdefault(t, []).extend(bubbles[int(bi)])
    # The destination's own walk-map tags too: the Moon's bubbles name none of theirs (their slice set stays unknown).
    destination = next(r['destination'] for r in tsv(fixtures / 'worlds.tsv') if r['world'] == world)
    tiles = {}
    for folder in str(packages).split(os.pathsep):       # a split dump: the update's copy of a package replaces the base's
        found = {}
        for t, family, _ in nav.list_tags(folder, f'ps4_{destination}_destina'):
            found.setdefault(family, []).append(t)
        tiles.update(found)
    for t in (t for found in tiles.values() for t in found):
        navs.setdefault(t, [])
    if not navs:
        print(f'd1-sandbox-map: {world}: no walk map found', file=sys.stderr)

    store = Tags(out / 'tags', packages, node)
    content_tags = set(host_tags)
    for b in export['bundles']:
        if b['rows']:
            content_tags.update(objects.row_tags_for(lambda pid: pkg_table(packages, pid), b['tag']))
    content = store.get(content_tags)
    keys = objects.collect_keys(content, {b['bundle'] for b in export['bundles']})
    rows = build_rows(export, keys, content, hosts, store.get(t for h in hosts for t in h[3:] if t))

    mesh = []
    for tag, body in sorted(store.get(navs).items()):
        layers = nav.decode_tag(body)
        if layers:
            verts, tris = mesh_of(layers[0])          # layer 0: the on-foot size (d1-navmesh.py's assumption)
            mesh.append({'tag': '0x%08x' % tag, 'set': slice_set_of(navs[tag]), 'verts': verts, 'tris': tris})
    doc = {'v': 1, 'world': world, 'build': '56578', 'rows': rows,
           'spawns': [{'p': list(p), 'yaw': h, 'set': slice_set_of(s)} for (p, h), s in spawns.items()], 'mesh': mesh}
    path = out / (world + '.map.json')
    part = out / (world + '.map.json.part')           # a run that is cut off leaves no half map behind
    with open(part, 'w', encoding='utf-8') as f:
        json.dump(doc, f, separators=(',', ':'))
    os.replace(part, path)
    return doc, path


def default_maps():
    """<user data>/ProjectTiger/sandbox/maps, or in D1_SANDBOX_DATA, as tools/script-host/tools/sandbox.mjs has it."""
    if os.environ.get('D1_SANDBOX_DATA'):
        return Path(os.environ['D1_SANDBOX_DATA']) / 'maps'
    if sys.platform == 'win32':
        user = os.environ.get('LOCALAPPDATA') or Path.home() / 'AppData' / 'Local'
    elif sys.platform == 'darwin':
        user = Path.home() / 'Library' / 'Application Support'
    else:
        user = os.environ.get('XDG_DATA_HOME') or Path.home() / '.local' / 'share'
    return Path(user) / 'ProjectTiger' / 'sandbox' / 'maps'


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('worlds', nargs='+', help='world names, e.g. strike_starfish')
    ap.add_argument('--bundles', help='bundle export folder (D1_BUNDLES_DIR)')
    ap.add_argument('--packages', help='packages folder (D1_NAV_PACKAGES)')
    ap.add_argument('--out', help='cache folder for the maps (D1_SANDBOX_MAPS)')
    a = ap.parse_args(argv)
    out = Path(a.out or os.environ.get('D1_SANDBOX_MAPS') or default_maps()).resolve()
    if out == d1paths.REPO.resolve() or d1paths.REPO.resolve() in out.parents:
        raise SystemExit(f'd1-sandbox-map: refusing to write inside the repository ({out}): the map is game data')
    node = os.environ.get('D1_NODE') or shutil.which('node')
    if not node:
        raise SystemExit('d1-sandbox-map: node not found (set D1_NODE)')
    packages = nav.packages_dir(a.packages)
    out.mkdir(parents=True, exist_ok=True)
    for world in a.worlds:
        doc, path = build_world(world, objects.bundles_dir(a.bundles), out, packages, node)
        print(f'{world}: {path} ({path.stat().st_size / 1e6:.1f} MB), {len(doc["spawns"])} player spawns, '
              f'{len(doc["mesh"])} walk-map tiles, {sum(len(m["tris"]) // 3 for m in doc["mesh"])} triangles')
        for kind, (n, m) in sorted(counts(doc['rows']).items()):
            if m or kind in objects.KIND.values():
                print(f'  {kind}: {m} of {n} rows with a place')
    return 0


if __name__ == '__main__':
    sys.exit(main())
