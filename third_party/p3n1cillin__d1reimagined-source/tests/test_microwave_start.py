# SPDX-License-Identifier: GPL-2.0-or-later
"""Fear's Embrace (mission_microwave) starts in slice set 0.

The original client's run starts in slice set 0 and reaches slice set 8 about 225 s later (a live
capture, 51539; a batch read of that capture showed set 8 alone and was wrong as a start). Slice set
0 serves the first two encounters (a and b), set 8 the others, so a start in 8 skips the first
fights. The committed world table and the scripts table must both say 0 for the quest's three
activity rows. Offline: committed fixtures only.
"""
import csv
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORLDS = ROOT / 'ps4/fixtures/56578/worlds/activities.tsv'
SCRIPTS = ROOT / 'ps4/fixtures/56578/scripts/activities.txt'
ROWS = (250, 251, 252)


def world_rows():
    lines = [l for l in WORLDS.read_text(encoding='utf-8').splitlines() if not l.startswith('# GENERATED')]
    return [r for r in csv.DictReader(lines, delimiter='\t') if r['world'] == 'mission_microwave']


class MicrowaveStartTest(unittest.TestCase):
    def test_world_table_starts_in_slice_set_zero(self):
        rows = world_rows()
        self.assertEqual(sorted(int(r['index']) for r in rows), list(ROWS))
        for r in rows:
            self.assertEqual(r['start_region'], '0', r['index'])

    def test_scripts_table_starts_in_slice_set_zero(self):
        found = {}
        for line in SCRIPTS.read_text(encoding='utf-8').splitlines():
            m = re.match(r'(\d+) mission_microwave .* start=(\d+) ', line)
            if m:
                found[int(m.group(1))] = int(m.group(2))
        self.assertEqual(found, {i: 0 for i in ROWS})


if __name__ == '__main__':
    unittest.main()
