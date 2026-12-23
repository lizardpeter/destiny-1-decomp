# SPDX-License-Identifier: GPL-2.0-or-later
"""read a tag and every tag it references (u32 0x80xxxxxx within +-RANGE of it), DEPTH levels deep, with
d1-oracle (bundlexport.py's Oracle), into OUT/_tags. Then zips what it read into OUT/_walk-<tag>.zip.
   tagwalk.py ORACLE PKGDIR EBOOT OUT TAG [DEPTH=3] [RANGE=0x800]      GAME DATA: write OUTSIDE any repository."""
import os, struct, sys, zipfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bundlexport import Oracle
exe, pkg, eboot, out, t0 = sys.argv[1:6]
t0 = int(t0, 16); depth = int(sys.argv[6]) if len(sys.argv) > 6 else 3; rng = int(sys.argv[7], 16) if len(sys.argv) > 7 else 0x800
tmp = os.path.join(out, '_tags'); os.makedirs(tmp, exist_ok=True)
o = Oracle(exe, pkg, eboot, tmp)
seen, level = set(), [t0]
for dep in range(depth + 1):
    nxt = []
    for t in level:
        if t in seen:
            continue
        seen.add(t)
        d = o.tag(t)
        if not d:
            continue
        for i in range(0, len(d) - 3, 4):
            v = struct.unpack_from('<I', d, i)[0]
            if v >> 24 == 0x80 and abs(v - t0) <= rng and v not in seen and (v >> 16) != 0x8080:
                nxt.append(v)
    level = nxt
    print(f'depth {dep}: {len(seen)} tags')
z = os.path.join(out, f'_walk-{t0:08x}.zip')
with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED) as zf:
    for t in sorted(seen):
        p = os.path.join(tmp, f'{t:08x}.bin')
        if os.path.exists(p):
            zf.write(p, f'{t:08x}.bin')
print(len(seen), 'tags ->', z)
