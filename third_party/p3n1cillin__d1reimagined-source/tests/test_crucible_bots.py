# SPDX-License-Identifier: GPL-2.0-or-later
"""The crucible bots' pure parts (offline): the spawn map and the aim calibration. No game, no emulator."""
import json
import math
import os
import random
import sys
import tempfile
import time
import unittest
from unittest import mock
from pathlib import Path

BODYLAB = Path(__file__).parents[1] / 'lab/crucible-bots/bodylab'
sys.path.insert(0, str(BODYLAB))
import spawnmap  # noqa: E402


def team_of(i):
    return 0 if i == 0 else i % 2


class SpawnMapTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.old_file = spawnmap.FILE
        spawnmap.FILE = str(Path(self.tmp.name) / 'spawnmap.json')
        random.seed(1)

    def tearDown(self):
        spawnmap.FILE = self.old_file
        self.tmp.cleanup()

    def test_no_knowledge_no_choice(self):
        m = spawnmap.SpawnMap('t')
        self.assertIsNone(m.choose(0, {0: (0, 0, 0)}, team_of))

    def test_spawns_closer_than_4m_merge(self):
        m = spawnmap.SpawnMap('t')
        m.add_spawn((0, 0, 0), 0)
        m.add_spawn((3, 0, 0), 0)
        m.add_spawn((10, 0, 0), 0)
        self.assertEqual(len(m.spawns), 2)

    def test_choice_avoids_enemies(self):
        m = spawnmap.SpawnMap('t')
        for xyz in ((0, 0, 0), (40, 0, 0), (0, 40, 0), (40, 40, 0)):
            m.add_spawn(xyz, 0)
        enemies = {1: (1, 1, 0), 3: (2, 0, 0)}   # both odd: team 1, standing on the first spawn
        for _ in range(50):
            pt = m.choose(0, enemies, team_of)
            self.assertGreaterEqual(min(math.dist(pt, e) for e in enemies.values()), 12)

    def test_respawn_after_a_second_is_recorded_with_facing(self):
        m = spawnmap.SpawnMap('t')
        m.observe(0.0, {0: (5, 5, 0), 1: (30, 0, 0)}, team_of=team_of)
        m.observe(1.0, {0: None, 1: (30, 0, 0)}, team_of=team_of)
        m.observe(3.5, {0: (50, 50, 0), 1: (30, 0, 0)}, yaw0=1.25, team_of=team_of)
        self.assertEqual(m.spawns, [[50, 50, 0, 0]])
        self.assertEqual(m.log[-1]['yaw'], 1.25)
        self.assertEqual(m.log[-1]['enemies'], [[30, 0, 0]])

    def test_save_and_reload(self):
        m = spawnmap.SpawnMap('t')
        m.add_spawn((1, 2, 3), 1)
        m.save()
        self.assertEqual(spawnmap.SpawnMap('t').spawns, [[1, 2, 3, 1]])
        self.assertEqual(spawnmap.SpawnMap('other').spawns, [])


class AimCalTests(unittest.TestCase):
    def setUp(self):
        try:
            import brain  # actions.py loads ctypes.wintypes at import time
        except (ImportError, ValueError) as exc:
            self.skipTest(f'brain.py does not import here: {exc}')
        self.cal = brain.AimCal()
        self.cal.bind({})
        random.seed(2)

    def test_bands(self):
        self.assertEqual([self.cal.band(d) for d in (5, 15, 40)], ['near', 'mid', 'far'])

    def test_offset_that_hits_wins(self):
        good = self.cal.GRID[5]
        for off in self.cal.GRID:
            for _ in range(20):
                self.cal.shot(5, off)
        for _ in range(10):
            self.cal.hit(5, good)
        self.assertEqual(self.cal.best()['near'][0], f'{good:+.3f}')
        picks = [self.cal.pick(5) for _ in range(400)]
        self.assertGreater(picks.count(good), 200)   # exploits the winner, still explores (25%)



class PrivateMatchTests(unittest.TestCase):
    """The Private Match helpers' pure parts (matchbots.py, pmmap.py): no game, no emulator."""

    @classmethod
    def setUpClass(cls):
        sys.path.insert(0, str(BODYLAB.parent / 'lab'))
        import pmmap
        import matchbots
        cls.pmmap, cls.matchbots = pmmap, matchbots

    def test_a_clear_map_needs_three_copies_and_twice_the_runner_up(self):
        from collections import Counter
        clear = self.pmmap.clear
        self.assertEqual(clear(Counter({131: 8, 152: 1})), 131)
        self.assertIsNone(clear(Counter({131: 2})), 'two copies are not a choice')
        self.assertIsNone(clear(Counter({131: 7, 144: 4})), 'content holding the same pair can outvote the lobby')
        self.assertIsNone(clear(Counter()))

    def test_limits_read_the_option_lists_by_index(self):
        table = [[0.0]] * 24
        table[1] = [2500.0, 5000.0, 10000.0, 15000.0, 20000.0, 30000.0]
        table[18] = [300.0, 420.0, 600.0, 720.0, 900.0, 1800.0]
        self.assertEqual(self.pmmap.limits([(1, 4), (18, 3), (21, 0)], table), (20000.0, 720))
        self.assertEqual(self.pmmap.limits([(99, 0)], table), (None, None), 'an option past the table is unknown')

    def test_the_activity_table_names_the_maps(self):
        # pmmap.table() needs no private input: without the mod's generated table it reads the committed
        # ps4/fixtures/56578/worlds/activities.tsv, so this runs (and passes) on CI.
        t = self.pmmap.table()
        maps = {i: r for i, r in t.items() if r[2].startswith('pvp_')}
        self.assertTrue(maps, 'the world table has Crucible maps')
        self.assertTrue(all(r[0] for r in maps.values()), 'every map row has its hash')

    def test_a_launched_playlist_finds_its_mode(self):
        d = json.load(open(self.matchbots.CRUCIBLE, encoding='utf-8'))
        for pl in d['playlists'][:20]:
            mode = self.matchbots.mode_for(pl['hash'])
            self.assertIsNotNone(mode, pl['name'])
            self.assertGreater(int(mode['max_players']), 0)
        self.assertIsNone(self.matchbots.mode_for(0x12345678), 'an unknown hash is not a Crucible playlist')

    def test_every_crucible_launch_gets_its_modes_brain_settings(self):
        env = self.matchbots.mode_env
        self.assertEqual(env({'id': 'control'}), {'CB_MODE': 'control', 'CB_CONTROL': 'auto'})
        self.assertEqual(env({'id': 'zone_control'})['CB_CONTROL'], 'auto')
        self.assertEqual(env({'id': 'clash'}), {'CB_MODE': 'clash', 'CB_CONTROL': ''}, 'zone play is cleared outside Control')
        self.assertEqual(env({})['CB_MODE'], '')
        d = json.load(open(self.matchbots.CRUCIBLE, encoding='utf-8'))
        for pl in d['playlists']:                 # matchmade playlists too, not only Private Match game types
            mode = self.matchbots.mode_for(pl['hash'])
            self.assertIn(env(mode)['CB_CONTROL'], ('auto', ''), pl['name'])

    def test_bots_join_odd_team_first_with_one_fireteam_per_team(self):
        lines = self.matchbots.bot_join_lines(5, ffa=False)
        ids = [int(l.split()[1], 16) & 0xFF for l in lines]
        self.assertEqual(ids, [1, 3, 5, 2, 4])
        teams = {int(l.split()[1], 16) & 0xFF: l.split()[2] for l in lines}
        self.assertEqual(len({teams[i] for i in (1, 3, 5)}), 1)
        self.assertEqual(len({teams[i] for i in (2, 4)}), 1)
        self.assertNotEqual(teams[1], teams[2])
        self.assertTrue(all(l.startswith('crucible-bot-join 0x') and l.endswith('\n') for l in lines))
        solo = self.matchbots.bot_join_lines(4, ffa=True)
        self.assertEqual(len({l.split()[2] for l in solo}), 4, 'free-for-all: a fireteam each')
        self.assertEqual(self.matchbots.bot_join_lines(0, ffa=False), [])

    def test_a_nav_scan_keeps_only_tags_with_layers(self):
        tiles, layers = self.matchbots.nav_tiles([{'layers': [1, 2]}, {'layers': []}, {'tag': 3}, {'layers': [4]}])
        self.assertEqual(len(tiles), 2)
        self.assertEqual(layers, 3)
        self.assertEqual(self.matchbots.nav_tiles({'layers': [1]})[1], 1, 'one tag, not a list')
        self.assertEqual(self.matchbots.nav_tiles([]), ([], 0))

    def test_a_reread_lobby_copy_is_checked_before_it_votes(self):
        rc = self.pmmap.read_copy
        wanted, allowed = {410}, {131, 152}
        self.assertEqual(rc([410, 131, 0xFFFF, 0xFFFF, 0, 0], wanted, allowed), (410, 131, None), 'no options')
        self.assertEqual(rc([410, 152, 2, 0, 1, 4, 18, 3], wanted, allowed), (410, 152, [(1, 4), (18, 3)]))
        self.assertIsNone(rc([411, 131, 0, 0], wanted, allowed), 'not a wanted mode')
        self.assertIsNone(rc([410, 999, 0, 0], wanted, allowed), 'not a map')
        self.assertIsNone(rc([410, 131, 0x200, 0], wanted, allowed), 'reused memory: no lobby pair')
        self.assertEqual(rc([410, 131, 2, 0, 1, 99, 0, 0], wanted, allowed)[2], None, 'an option value past 63 is not kept')
        self.assertIsNone(rc([410, 131], wanted, allowed))


def _hex_blob(src, name):
    """The bytes of `NAME = bytes.fromhex('..' '..')` in a source file, read without importing it (the lab
    modules load ctypes.wintypes and attach to a game at import)."""
    import re
    m = re.search(name + r" = bytes\.fromhex\(((?:\s*'[0-9a-f]+'\s*)+)\)", src)
    return bytes.fromhex(''.join(re.findall(r"'([0-9a-f]+)'", m.group(1)))) if m else None


class CaveAndAddressTests(unittest.TestCase):
    """The code caves' shapes and the address labels, read from the sources (no game, no emulator)."""

    def test_each_cave_names_each_patch_slot_once(self):
        # actions.py fills the 8-byte slots 0x11.. (data), 0x22.. (the game function), 0x33.. (the next cave) by
        # searching for them: a slot missing or repeated would patch the wrong bytes.
        src = (BODYLAB / 'actions.py').read_text(encoding='utf-8')
        for name in ('RAY_CAVE', 'LOS_CAVE'):
            cave = _hex_blob(src, name)
            self.assertIsNotNone(cave, name)
            for tag in (0x11, 0x22, 0x33):
                self.assertEqual(cave.count(bytes([tag]) * 8), 1, f'{name} slot {tag:#x}')

    def test_the_guard_replays_the_bytes_it_replaces_and_counts_after_its_slots(self):
        src = (BODYLAB / 'guard82b.py').read_text(encoding='utf-8')
        cave = _hex_blob(src, 'CAVE')
        orig = _hex_blob(src, 'ORIG')
        self.assertEqual(cave.count(orig), 1, 'the original instructions run once in the cave')
        self.assertEqual(cave.count(b'\x11' * 8), 1)
        self.assertEqual(cave.count(b'\x22' * 8), 1)
        cnt = int(src.split('CNT = ')[1].split()[0])
        self.assertEqual(cnt, len(cave) - 4, 'the refusal counter is the cave\'s last 4 bytes')
        self.assertEqual(cave.find(b'\x22' * 8) + 8, cnt, 'the counter follows the last slot')

    def test_every_eboot_address_is_labelled_for_its_build(self):
        # AGENTS.md: addresses belong to a build. A file with a module-level eboot address (0x10000 and up) either
        # labels it 56578 on its line or says so for all its addresses in its ADDRESS PROVENANCE header.
        import re
        checked = 0
        for f in sorted(BODYLAB.glob('*.py')):
            src = f.read_text(encoding='utf-8')
            header = 'ADDRESS PROVENANCE' in src[:600] and 'build 56578' in src[:600]
            for line in src.splitlines():
                if re.match(r'^[A-Z_][A-Z0-9_]*(?:, [A-Z_][A-Z0-9_]*)* = 0x[0-9A-Fa-f]{5,}\b', line):
                    checked += 1
                    self.assertTrue(header or '56578' in line, f'{f.name}: {line.strip()}')
        self.assertGreater(checked, 10, 'the lab code has eboot addresses to check')

    def test_new_tools_parse_and_carry_the_licence(self):
        import ast
        for name in ('raypulse.py', 'loadtrack.py'):
            src = (BODYLAB / name).read_text(encoding='utf-8')
            ast.parse(src, name)
            self.assertTrue(src.startswith('# SPDX-License-Identifier: GPL-2.0-or-later'), name)



class StrikeModeTests(unittest.TestCase):
    """brain.py's strike helpers when the lab's private files are missing (no game, no emulator)."""

    def setUp(self):
        import brain
        self.brain = brain
        self.env = {k: os.environ.pop(k, None) for k in ('CB_BUNDLES_DIR', 'CB_HAZARDS_FILE')}
        self.saved = (brain.MAP_KEY, dict(brain._ROWKEY), dict(brain._HZ), dict(brain._PH), dict(brain._SF))
        brain.MAP_KEY = 'testworld'
        brain._ROWKEY.clear()
        brain._HZ.update(file=None, v={})

    def tearDown(self):
        b = self.brain
        b.MAP_KEY = self.saved[0]
        b._ROWKEY.clear()
        b._ROWKEY.update(self.saved[1])
        b._HZ.update(self.saved[2])
        b._PH.update(self.saved[3])
        b._SF.update(self.saved[4])
        for k, v in self.env.items():
            os.environ.pop(k, None)
            if v is not None:
                os.environ[k] = v

    def test_no_bundles_dir_skips_the_lookup(self):
        with mock.patch.object(self.brain, 'script_waiting', lambda: None):
            self.assertEqual(self.brain.wanted_types(), set())
        self.assertNotIn('testworld', self.brain._ROWKEY)

    def test_bundles_dir_maps_row_names_to_types(self):
        with tempfile.TemporaryDirectory() as d:
            export = {'bundles': [{'bundle': 0xAB, 'rows': [{'typeId': 1, 'typeIndex': 7, 'name': 'squad_a'}]}]}
            Path(d, 'testworld.json').write_text(json.dumps(export), encoding='utf-8')
            os.environ['CB_BUNDLES_DIR'] = d
            with mock.patch.object(self.brain, 'script_waiting', lambda: None), \
                    mock.patch.dict(self.brain._SW, {'wanted': ['squad_a']}):
                self.assertEqual(self.brain.wanted_types(), {'ab/7'})

    def test_no_hazards_file_means_no_hazards(self):
        self.assertEqual(self.brain.hazards(), {})
        self.brain._PH.update(t=time.time(), v=1)
        self.assertEqual(self.brain.hazard_clamp((10.0, 0.0, 0.0), (20.0, 0.0, 0.0)), (10.0, 0.0, 0.0))

    def test_hazards_file_pushes_a_goal_to_the_circle_edge(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d, 'hazards.json')
            path.write_text(json.dumps({'testworld': [[10.0, 0.0, 2.0]]}), encoding='utf-8')
            os.environ['CB_HAZARDS_FILE'] = str(path)
            self.brain._PH.update(t=time.time(), v=1)
            x, y, _ = self.brain.hazard_clamp((10.0, 0.0, 0.0), (20.0, 0.0, 0.0))
            self.assertAlmostEqual(x, 13.0)
            self.assertAlmostEqual(y, 0.0)
            self.brain._PH.update(t=time.time(), v=0)       # outside phases 1-2 nothing moves
            self.assertEqual(self.brain.hazard_clamp((10.0, 0.0, 0.0), (20.0, 0.0, 0.0)), (10.0, 0.0, 0.0))

    def test_unreadable_hazards_file_means_no_hazards(self):
        os.environ['CB_HAZARDS_FILE'] = str(Path(tempfile.gettempdir(), 'no-such-hazards.json'))
        self.assertEqual(self.brain.hazards(), {})

    def test_missing_useat_helper_is_logged_and_nothing_starts(self):
        b = self.brain
        real = os.path.exists
        said = []
        b._SF['use_at'] = 0.0
        b.os.path.exists = lambda p: True if str(p).endswith('.interactions.csv') else real(p)
        try:
            self.assertFalse(b.use_interaction(said.append))
        finally:
            b.os.path.exists = real
        self.assertEqual(len(said), 1)
        self.assertIn('useat.py is not in this folder', said[0])


if __name__ == '__main__':
    unittest.main()
