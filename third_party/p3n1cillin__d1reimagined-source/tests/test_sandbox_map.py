# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/ps4_setup/d1-sandbox-map.py on synthetic tag bytes and rows: no game is read."""
import importlib.util
import math
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('sandbox_map_under_test', ROOT / 'tools/ps4_setup/d1-sandbox-map.py')
M = importlib.util.module_from_spec(spec)
sys.modules['sandbox_map_under_test'] = M
spec.loader.exec_module(M)

G = 0x11223344                                                  # a made-up bundle hash
QUARTER = (0.0, 0.0, math.sqrt(0.5), math.sqrt(0.5))            # 90 degrees around z


def object_host(*positions):
    """Placement records: the class word, then at the next 16-byte boundary a quaternion, a position and a scale."""
    b = bytearray(16 + 64 * len(positions))
    for k, p in enumerate(positions):
        struct.pack_into('<I', b, 16 + 64 * k, M.PLACEMENT)
        struct.pack_into('<8f', b, 32 + 64 * k, *QUARTER, *p, 1.0)
    return bytes(b)


def squad_definition(point, area):
    b = bytearray(0x200)
    for field, at, stride in ((0x30, 0x100, 0x30), (0x40, 0x180, 0x20)):
        struct.pack_into('<Qq', b, field, 1, at - (field + 8) - 0x10)
    struct.pack_into('<3f', b, 0x100, *point)
    struct.pack_into('<4f', b, 0x110, *QUARTER)
    struct.pack_into('<4f', b, 0x180, *area, 5.0)
    return bytes(b)


def volume(points, key=0x40, at=0x200):
    b = bytearray(0x300)
    struct.pack_into('<Qq', b, key + 0xC4, len(points), at - (key + 0xCC))
    struct.pack_into('<QI', b, at, len(points), M.POINT_CLASS)
    for k, p in enumerate(points):
        struct.pack_into('<4f', b, at + 16 + 16 * k, *p, 1.0)
    return b


class Decoding(unittest.TestCase):
    def test_object_placements(self):
        self.assertEqual(M.placements(object_host((1.0, 2.0, 3.0), (0.0, 0.0, 0.0))), [([1.0, 2.0, 3.0], 90.0)])

    def test_squad_points_have_a_facing_areas_none(self):
        self.assertEqual(M.squad_places(squad_definition((1.0, 2.0, 3.0), (4.0, 5.0, 6.0))),
                         [([1.0, 2.0, 3.0], 90.0), ([4.0, 5.0, 6.0], None)])
        self.assertEqual(M.squad_places(b'\0' * 8), [])

    def test_volume_polygon(self):
        d = volume([(0.0, 0.0, 1.0), (2.0, 0.0, 1.0), (0.0, 2.0, 1.0)])
        self.assertEqual(M.polygon(d, 0x40), [[0.0, 0.0], [2.0, 0.0], [0.0, 2.0]])
        struct.pack_into('<I', d, 0x208, 0)                     # not a point list
        self.assertIsNone(M.polygon(d, 0x40))

    def test_mesh_is_fanned_and_keeps_used_vertices_only(self):
        layer = {'verts': [(9, 9, 9), (0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)], 'polys': [(1, 2, 3, 4)]}
        verts, tris = M.mesh_of(layer)
        self.assertEqual((len(verts), tris), (12, [0, 1, 2, 0, 2, 3]))

    def test_slice_set_of(self):
        self.assertEqual(M.slice_set_of([9, 8]), 8)
        self.assertIsNone(M.slice_set_of([8, 16]))


class Rows(unittest.TestCase):
    def test_rows_get_their_places_and_bound_volume(self):
        names = [(M.TYPE_OBJECT, 'o_door'), (M.TYPE_SQUAD, 'sq_a'), (M.TYPE_MONITOR, 'pm_a'),
                 (M.TYPE_VOLUME, 'tv_a'), (M.TYPE_NAV, 'ap_a'), (M.TYPE_SQUAD, 'sq_nowhere')]
        export = {'slices': [{'slice_set': 8, 'bundles': [G]}],
                  'bundles': [{'bundle': G, 'rows': [{'typeId': t, 'name': n} for t, n in names]}]}
        keys = {(G, M.TYPE_NAV, 4): {'nav_pos': [7.0, 8.0, 9.0]}}
        monitor = struct.pack('<IHH', G, M.TYPE_VOLUME, 3)
        hosts = [[G, M.TYPE_OBJECT, 0, 1, 0], [G, M.TYPE_SQUAD, 1, 2, 3], [G, M.TYPE_MONITOR, 2, 4, 0]]
        tags = {1: object_host((1.0, 2.0, 3.0)), 3: squad_definition((1.0, 1.0, 1.0), (2.0, 2.0, 2.0)), 4: monitor}
        rows = M.build_rows(export, keys, {}, hosts, tags)
        self.assertEqual(rows['0x11223344/4/0']['places'], [{'p': [1.0, 2.0, 3.0], 'yaw': 90.0, 'src': 'object'}])
        self.assertEqual([p['src'] for p in rows['0x11223344/1/1']['places']], ['spawn', 'spawn'])
        self.assertEqual(rows['0x11223344/28/2']['volume'], '0x11223344/58/3')
        self.assertEqual(rows['0x11223344/44/4']['places'][0]['src'], 'nav')
        self.assertEqual((rows['0x11223344/1/5']['places'], rows['0x11223344/1/5']['set']), ([], 8))
        self.assertEqual(M.counts(rows)['squad'], (2, 1))

    def test_refuses_an_output_folder_inside_the_repository(self):
        with self.assertRaises(SystemExit) as e:
            M.main(['some_world', '--out', str(ROOT / 'private-maps')])
        self.assertIn('inside the repository', str(e.exception))


if __name__ == '__main__':
    unittest.main()
