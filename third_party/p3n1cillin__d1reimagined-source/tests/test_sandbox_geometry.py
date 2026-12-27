# SPDX-License-Identifier: GPL-2.0-or-later
"""d1-sandbox-geometry.py's own part (no game files): which bubbles it names, and where it refuses to write."""
import importlib.util
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / 'tools' / 'ps4_setup' / 'd1-sandbox-geometry.py'
spec = importlib.util.spec_from_file_location('d1_sandbox_geometry', SCRIPT)
geometry = importlib.util.module_from_spec(spec)
spec.loader.exec_module(geometry)


class SandboxGeometry(unittest.TestCase):
    def test_every_bubble_of_a_world_once_with_its_lowest_slice_set(self):
        found = geometry.bubbles('act_mars_m01_valley')
        self.assertTrue(found[0].startswith('0x4a8c5926:0:0'))
        self.assertEqual(len(found), len({f.rsplit(':', 1)[0] for f in found}))
        self.assertIn('0x4a8c5926:18:144', found)          # slice sets 144 and 145
        self.assertEqual(geometry.bubbles('no_such_world'), [])

    def test_output_inside_the_repository_is_refused(self):
        with self.assertRaises(SystemExit) as stop:
            geometry.main(['act_mars_m01_valley', '--out', str(geometry.d1paths.REPO / 'out')])
        self.assertIn('inside the repository', str(stop.exception))


if __name__ == '__main__':
    unittest.main()
