# SPDX-License-Identifier: GPL-2.0-or-later
"""read content tags from YOUR packages with d1-oracle (bundlexport.py's Oracle) into OUT/_tags/<tag>.bin.
   tagdump.py ORACLE PKGDIR EBOOT OUT FIRST_TAG LAST_TAG      (hex, inclusive; e.g. 0x80cc3b90 0x80cc3c10)
GAME DATA: write OUTSIDE any repository."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bundlexport import Oracle
exe, pkg, eboot, out = sys.argv[1:5]
a, b = int(sys.argv[5], 16), int(sys.argv[6], 16)
tmp = os.path.join(out, '_tags'); os.makedirs(tmp, exist_ok=True)
o = Oracle(exe, pkg, eboot, tmp)
got = 0
for t in range(a, b + 1):
    d = o.tag(t)
    if d:
        got += 1
        print(f'{t:#x} {len(d)} bytes')
    else:
        print(f'{t:#x} not read')
print(f'{got} of {b - a + 1} read')
