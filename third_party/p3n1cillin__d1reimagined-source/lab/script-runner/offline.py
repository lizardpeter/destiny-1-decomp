# SPDX-License-Identifier: GPL-2.0-or-later
"""Offline replay: py -3 offline.py SCRIPTS_FOLDER ACTIVITY EXPORT_JSON. A simulated game (fakehost.py)."""
import os, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import fakehost
rt, ev = fakehost.run([sys.argv[1]], sys.argv[2], sys.argv[3], quiet=True)
for e in ev:
    if e[1] in ('phase', 'activity_complete', 'ended', 'error', 'missing', 'lifetime'):
        print(f'{e[0]:7.1f}s  {e[1]:18} {e[2]}  {e[3]}')
print('unresolved:', len(rt.unresolved))
