# SPDX-License-Identifier: GPL-2.0-or-later
# Synthetic inputs (the record values, groups and bundle tags below are made up for the tests, not game
# values), and the repository's own fixtures.
import importlib.util
import re
import tempfile
import unittest
from pathlib import Path

TOOL = Path(__file__).parents[1] / 'tools/ps4_setup/d1-tower-npcs.py'
SPEC = importlib.util.spec_from_file_location('tower_npcs', TOOL)
M = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(M)

TAIL = '0x808022A5 ffff00aa'
HAND = f'''# header
0x8d3f1166 0x1 0 1 1 {TAIL}
0x8d3f1166 0x1 1 1 1 {TAIL}
0x8d3f1166 0x6 0 1 0
'''
TABLE = '''# GENERATED
bundle_tag\tgroup\tlookup_bubble\tclients
0x80c7a31a\t0x8CC31436\t5\t1:0:10 1:1:10 12:0:11
0x80c7a2ee\t0x19d43443\t6\t1:0:10
0x11111111\t0x22222222\t7\t1:0:10
'''
WT = '''# city_tower_default1 in a comment stays
0    city_tower_default1   0x40aebf90  sensor-clients-city_tower_default1-squads.txt  0
1    city_tower_default1   0x40aebf90  sensor-clients-city_tower_default1-squads.txt  0
165  other_world           0x40aebf90  other.txt  25
'''
ACTIVITIES = '''# GENERATED
index\tworld\tstart_region
0\tcity_tower_default1\t77
1\tcity_tower_default1\t77
2\tother_world\t5
'''


class TowerNpcs(unittest.TestCase):
    def test_build(self):
        lines, added, squads = M.build(HAND.split('\n')[:-1], TABLE.split('\n')[:-1])
        self.assertEqual((added, squads), (4, 3))
        self.assertIn(f'0x8cc31436 0x1 0 1 0 {TAIL}', lines)
        self.assertIn('0x8cc31436 0xc 0 1 1', lines)
        self.assertNotIn('0x22222222', ' '.join(lines))
        self.assertEqual(sum('DIAGNOSTIC STAND-IN' in l for l in lines), 2)

    def test_nobody_stands_where_the_recordings_have_nobody(self):
        table = ['0x80c7a31a\t0x8CC31436\t5\t1:39:11 1:41:11 1:44:11', '0x80c7a2ee\t0x19d43443\t6\t1:9:11 1:38:11']
        lines, _, squads = M.build(HAND.split('\n')[:-1], table)
        self.assertEqual(squads, 2)
        for vendor in (39, 44):  # 44: Eris Morn
            self.assertIn(f'0x8cc31436 0x1 {vendor} 1 1 {TAIL}', lines)
        for row in ('0x8cc31436 0x1 41', '0x19d43443 0x1 9', '0x19d43443 0x1 38'):
            self.assertIn(f'{row} 1 1', lines)

    def test_tower_north_has_no_playtest_vendor_and_xur_only_on_his_weekend(self):
        rows = {tuple(l.split()[1:3]): l.split()[5:] for l in M.read_lines(TOOL.parents[2] / 'ps4/fixtures/56578' / M.HAND)
                if l.startswith(f'{M.NORTH_GROUP} 0x1 ')}
        self.assertEqual(rows['0x1', '41'], [])
        self.assertEqual(rows['0x1', '38'][0], '#xur')

    def test_a_recorded_value_replaces_the_stand_in(self):
        lines = ['# c', f'0x8d3f1166 0x1 0 1 1 {TAIL}', '0x8d3f1166 0x2 1 1 1', '0x8d3f1166 0x1 2 1 1 #xur ' + TAIL]
        people = ['# c', '0x8d3f1166\t0x1\t0\tsq\t0x8080071E\taa\t1\t1', '0x8d3f1166\t0x2\t1\tm\t0x80800868\tbb\t1\t1']
        out, valued = M.apply_people(lines, people)
        self.assertEqual(valued, 2)
        self.assertEqual(out, ['# c', '0x8d3f1166 0x1 0 1 1 0x8080071E aa', '0x8d3f1166 0x2 1 1 1 0x80800868 bb', lines[3]])

    def test_the_repos_recorded_people(self):
        fx = TOOL.parents[2] / 'ps4/fixtures/56578'
        rows = [l.split('\t') for l in M.read_lines(fx / M.PEOPLE) if not l.startswith('#')]
        data = {(int(f[0], 16), int(f[1], 16), int(f[2])): f for f in rows}
        self.assertEqual(len(data), len(rows), 'one row per record')
        groups = {0x8d3f1166, 0x8cc31436, 0x19d43443}
        # squads, members, objects, objectives, idle performances: each type's value has one size. No player
        # record (type 12) is in the file.
        sizes = {1: 124, 2: 2312, 3: 28, 4: 240, 40: 48}
        tags = {1: '0x8080071E', 2: '0x80800868', 3: '0x808004FA', 4: '0x808007D9', 40: '0x80800556'}
        names = set()
        for (group, kind, _), f in data.items():
            self.assertEqual(len(f), 8)
            self.assertIn(group, groups)
            self.assertEqual(f[4], tags[kind])
            value = bytes.fromhex(f[5])
            self.assertEqual(len(value), sizes[kind])
            self.assertTrue(0 < int(f[6]) <= int(f[7]))
            names.add((group, kind, f[3]))
            # Nothing that names a person: no account or character id (a small high word over a low word), no name in text.
            for o in range(0, len(value) - 7, 4):
                low, high = (int.from_bytes(value[o + i:o + i + 4], 'little') for i in (0, 4))
                self.assertFalse(low and high in (0x20000000, 0x40000000), f[3])
            self.assertIsNone(re.search(rb'[ -~]{6}', value), f[3])
        self.assertEqual(len(names), len(data), 'a row name names one record of its group and type')
        self.assertNotIn((0x8d3f1166, 1, 38), data, "Xur keeps the #xur stand-in")
        self.assertNotIn((0x8d3f1166, 2, 39), data)

        hand = M.read_lines(fx / M.HAND)
        lines, _, _ = M.build(hand, M.read_lines(fx / M.TABLE))
        out, valued = M.apply_people(lines, M.read_lines(fx / M.PEOPLE))
        self.assertEqual(valued, len(data), 'every recorded record is in the list')
        records = {(int(m.group(1), 16), int(m.group(2), 16), int(m.group(3))): l.split()
                   for l, m in ((l, M.RECORD.match(l)) for l in out) if m and int(m.group(1), 16) in groups}
        for key, f in records.items():
            if key[1] in (1, 2, 40) and key not in data:
                self.assertIn(key, {(0x8d3f1166, 1, 38), (0x8d3f1166, 2, 39)}, 'no recording of this record')
        self.assertIn('#xur', records[0x8d3f1166, 1, 38])
        count = lambda kind: sum(1 for k in data if k[1] == kind)
        self.assertEqual([count(k) for k in (1, 2, 3, 4, 40)], [48, 76, 4, 4, 66])

    def test_existing_not_duplicated(self):
        hand = HAND.split('\n')[:-1] + ['0x8cc31436 0x1 0 1 0']
        _, added, _ = M.build(hand, TABLE.split('\n')[:-1], ['0x80c7a31a'])
        self.assertEqual(added, 2)

    def test_no_tail(self):
        with self.assertRaises(ValueError):
            M.build(['0x8d3f1166 0x6 0 1 0'], [])

    def test_bad_record(self):
        with self.assertRaises(ValueError):
            M.build(HAND.split('\n')[:-1], ['0x80c7a31a\t0x1\t5\t1:0:1'])

    def test_cli(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            fx = d / 'fx'
            (fx / 'mission').mkdir(parents=True)
            (fx / 'worlds').mkdir()
            (fx / M.HAND).write_text(HAND, newline='')
            (fx / M.TABLE).write_text(TABLE, newline='')
            (fx / M.WORLD_TABLE).write_text(WT, newline='')
            (fx / M.ORBIT_TABLE).write_text(WT + '# the orbit one\n', newline='')
            (fx / M.ACTIVITIES).write_text(ACTIVITIES, newline='')
            out = d / 'o' / 'all.txt'
            wt = d / 'o' / 'wt.txt'
            orbit = d / 'o' / 'orbit.txt'
            self.assertEqual(M.main(['--fixtures', str(fx), '--out', str(out), '--world-table', str(wt), '--orbit-table', str(orbit)]), 0)
            self.assertTrue(out.read_text().startswith(HAND))
            want = WT.replace('sensor-clients-city_tower_default1-squads.txt  0', 'all.txt  77')
            self.assertEqual(wt.read_text(), want)
            self.assertEqual(orbit.read_text(), want + '# the orbit one\n')
            # with the recorded people beside the hand list, the written list carries them
            (fx / M.PEOPLE).write_text('0x8d3f1166\t0x1\t0\tsq\t0x8080071E\tabcd\t1\t1\n', newline='')
            self.assertEqual(M.main(['--fixtures', str(fx), '--out', str(out)]), 0)
            self.assertIn('0x8d3f1166 0x1 0 1 1 0x8080071E abcd\n', out.read_text())

    def test_a_changed_table_or_no_single_start_is_an_error(self):
        with self.assertRaises(ValueError):
            M.retarget_world_table(WT.replace('1    city', '1    town'), 'all.txt', '77')
        with self.assertRaises(ValueError):
            M.tower_start(ACTIVITIES.replace('1\tcity_tower_default1\t77', '1\tcity_tower_default1\t78').splitlines())

    def test_the_repos_tables_start_on_the_plaza(self):
        fx = TOOL.parents[2] / 'ps4/fixtures/56578'
        start = M.tower_start(M.read_lines(fx / M.ACTIVITIES))
        # the plaza's bundle, whose characters the new list adds, is in the area the start slice set belongs to
        bubble = next(r.split('\t')[2] for r in M.read_lines(fx / M.TABLE) if r.startswith(M.DEFAULT_BUNDLES[0]))
        self.assertEqual(int(start) // 8, int(bubble))
        for table in (M.WORLD_TABLE, M.ORBIT_TABLE):
            text = M.retarget_world_table((fx / table).read_text(encoding='utf-8'), 'all.txt', start)
            self.assertEqual(text.count(f'  all.txt  {start}\n'), 2)


if __name__ == '__main__':
    unittest.main()
