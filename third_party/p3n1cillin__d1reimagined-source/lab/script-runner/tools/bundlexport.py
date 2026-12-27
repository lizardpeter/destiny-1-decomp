# SPDX-License-Identifier: GPL-2.0-or-later
"""Our own activity-bundle exporter - the content export the script sidecar reads (D1_BUNDLES_DIR),
without Blam Network's tiger. Reads each bundle tag from YOUR packages with d1-oracle (the client's own Oodle
under Unicorn) and parses the row table found by inspection of 56578 tags:
  tag +0x08 u32 the world's hash, +0x0C u32 bundle hash (= the sensor group), +0x18 u64 row count, +0x20 u64 offset relative to +0x20 (+0x10);
  rows (block class 0x808007D3), 0x10 each: u64 type id, u64 offset to the row's name, relative to that field.
World slices and their bundle tags come from the app's committed worlds/slice-sets.tsv (global, authoritative,
private tags) and scripts/slice-states.tsv (state hashes). Output = export-bundles.mjs's shape:
  <out>/<world>.json {build, bundles:[{bundle, rows:[{name,nameHash,typeId,typeIndex}], slotted, tag, tags}], slices, world}
Not exported (tiger reads them from linked tags): squad cells, objective tasks, import identifiers, sequences.
GAME DATA: write OUTSIDE any repository.   bundlexport.py ORACLE PKGDIR EBOOT FIXTURES OUT WORLD [WORLD..]"""
import json, os, struct, subprocess, sys

def fnv1(s):
    h = 0x811C9DC5
    for c in s.encode():
        h = (h * 0x01000193) & 0xFFFFFFFF; h ^= c
    return h

class Oracle:
    def __init__(self, exe, pkgdir, eboot, tmp):
        env = dict(os.environ, D1_PKGDIR=pkgdir, D1_EBOOT=eboot)
        self.p = subprocess.Popen([exe, 'serve'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, env=env, text=True)
        self.tmp = tmp
    def tag(self, t):
        out = os.path.join(self.tmp, f'{t:08x}.bin')
        if not os.path.exists(out):
            self.p.stdin.write(json.dumps({'args': ['oodle', 'entry', '--tag', f'{t:#x}', '-o', out, '--hex', '0'], 'cwd': None}) + '\n')
            self.p.stdin.flush()
            while True:
                l = self.p.stdout.readline()
                if not l or l.startswith('\x01D1-ORACLE-END'):
                    break
        return open(out, 'rb').read() if os.path.exists(out) else None

def rows_of(d):
    n = struct.unpack_from('<Q', d, 0x18)[0]
    first = 0x20 + struct.unpack_from('<Q', d, 0x20)[0] + 0x10   # the list's own count copy, then the rows
    if n == 0:
        return []
    if not (0 < n < 100000) or first + n * 0x10 > len(d) or struct.unpack_from('<I', d, first - 8)[0] != 0x808007D3:
        raise ValueError(f'row block not where expected (n {n}, first {first:#x})')
    out = []
    for i in range(n):
        at = first + 0x10 * i
        typ = struct.unpack_from('<Q', d, at)[0]
        rel = struct.unpack_from('<q', d, at + 8)[0]
        s = at + 8 + rel
        e = d.index(b'\0', s)
        name = d[s:e].decode('utf-8', 'replace')
        out.append({'name': name, 'nameHash': fnv1(name), 'typeId': typ, 'typeIndex': i})
    return out

def tsv(path):
    head = None
    for l in open(path, encoding='utf-8'):
        if l.startswith('#'):
            continue
        c = l.rstrip('\n').split('\t')
        if head is None:
            head = c; continue
        yield dict(zip(head, c))

def main():
    exe, pkgdir, eboot, fixtures, out, *worlds = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    tmp = os.path.join(out, '_tags'); os.makedirs(tmp, exist_ok=True)
    orc = Oracle(exe, pkgdir, eboot, tmp)
    states = {(r['world'], int(r['slice_set'])): int(r['state_hash'], 16) for r in tsv(os.path.join(fixtures, 'scripts', 'slice-states.tsv'))}
    problems = []
    for world in worlds:
        slices, bundles = [], {}
        for r in tsv(os.path.join(fixtures, 'worlds', 'slice-sets.tsv')):
            if r['world'] != world:
                continue
            tags = []
            for col in ('global', 'authoritative', 'private'):
                tags += [int(t, 16) for t in r.get(col, '-').split(',') if t not in ('-', '')]
            hashes = []
            for t in tags:
                d = orc.tag(t)
                if d is None:
                    problems.append(f'{world}: tag {t:#x} not read'); continue
                h = struct.unpack_from('<I', d, 0xC)[0]
                hashes.append(h)
                if h not in bundles:
                    try:
                        rows = rows_of(d)
                        bundles[h] = {'bundle': h, 'rows': rows, 'slotted': len(rows), 'tag': t, 'tags': []}
                    except (ValueError, struct.error) as e:
                        problems.append(f'{world}: tag {t:#x}: {e}')
                # one bundle can have a tag of its own for the area it is loaded in full in, and an outline for the others
                if h in bundles and t not in bundles[h]['tags']:
                    bundles[h]['tags'].append(t)
            ss = int(r['slice_set'])
            slices.append({'bundles': list(dict.fromkeys(hashes)), 'region_hash': int(r['region_hash'], 16), 'slice_set': ss,
                           'state_hash': states.get((world, ss), 0), 'valid': r['valid'] == '1'})
        doc = {'build': '56578.17.04.12.1251.evil', 'bundles': list(bundles.values()), 'generator': 'lab/script-runner tools/bundlexport.py (no tiger)',
               'slices': slices, 'world': world}
        json.dump(doc, open(os.path.join(out, f'{world}.json'), 'w'))
        print(f'{world}: {len(slices)} slice sets, {len(bundles)} bundles, {sum(len(b["rows"]) for b in bundles.values())} rows', flush=True)
    for p in problems[:20]:
        print('  problem:', p)

if __name__ == '__main__':
    main()
