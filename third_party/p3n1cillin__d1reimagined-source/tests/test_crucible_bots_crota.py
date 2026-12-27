# SPDX-License-Identifier: GPL-2.0-or-later
"""The bots in Crota's End (lab/crucible-bots/bodylab/crota.py) and what they do with their hands (hands.py, carry.py), offline: made-up rooms, a
made-up game, no emulator, no private input."""
import json
import math
import struct
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

BOTS = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots'
sys.path.insert(0, str(BOTS / 'bodylab'))
import crota  # noqa: E402
import hands  # noqa: E402
import raid  # noqa: E402

DOOR, WALLS = crota.L + '.no_exit_door', ('no_wall_device_1', 'no_wall_device_2')


def turned(p, a, about=(100.0, 200.0)):
    """A made-up place, the whole room turned by a quarter so many times and put somewhere else."""
    x, y = p[0], p[1]
    for _ in range(a):
        x, y = -y, x
    return [x + about[0], y + about[1], p[2]]


def room(quarters=0):
    """The crystal room as this file makes it up: the window looks along x, the arena is ten metres lower, a hall to either side."""
    t = lambda *p: turned(p, quarters)
    box = lambda lo, hi: [[min(a, b) for a, b in zip(lo, hi)], [max(a, b) for a, b in zip(lo, hi)]]
    obj = {'barriers.o_window_barrier': t(0, 0, 10), 'dark_lens.o_throne_static': t(40, 0, 0), 'specops_lens_bridge.o_bridge0': [0.0, 50.0, 0.0],
           crota.NEAR[0][2]: [0.0, 30.0, 0.0], crota.FAR[0][2]: [0.0, 110.0, 5.0]}
    vol = {'tv_left_hall': box(t(16, 35, 8), t(24, 45, 20)), 'tv_right_hall': box(t(16, -45, 8), t(24, -35, 20)), 'tv_bridge_crossed': [[-50.0, 90.0, 0.0], [50.0, 190.0, 20.0]]}
    return obj, vol


def brain_stub():
    return types.SimpleNamespace(NAV=None, ENEMIES={}, YOU_DOWN={}, YOUR_STEPS=[], HOLD_JOB={}, HOLD_WAIT={}, HOLD_BOXES={}, POSES={}, INVULN=set(), carried=lambda g, now: None,
                                 eye_h=lambda: 1.6)


class Places(unittest.TestCase):
    def test_the_rooms_come_from_the_raids_own_things(self):
        for quarters in range(4):
            with self.subTest(quarters=quarters):
                obj, vol = room(quarters)
                self.assertEqual(crota.learn(obj, vol), [])
                left, right = crota.AT.halls['left'], crota.AT.halls['right']
                self.assertAlmostEqual(crota.to_left(left), 40.0, 3)
                self.assertAlmostEqual(crota.to_left(right), -40.0, 3)
                self.assertAlmostEqual(crota.outside(left), 20.0, 3)
                self.assertAlmostEqual(crota.outside(obj['dark_lens.o_throne_static']), 40.0, 3)
                for p in crota.AT.posts:
                    self.assertLess(crota.d2(p, obj['barriers.o_window_barrier']), 8.0, 'they stand at the window')
                for above, below in crota.AT.drops:
                    self.assertLess(below[2], above[2] - 5.0, 'a way down')
                    self.assertGreater(crota.outside(below), crota.outside(above))

    def test_the_lines_of_the_bridge(self):
        crota.learn(*room())
        self.assertLess(crota.AT.bridge, crota.AT.gap)
        self.assertLess(crota.AT.gap, crota.AT.crossed)
        self.assertFalse(crota.far_side((0.0, 40.0, 0.0)))
        self.assertTrue(crota.far_side((0.0, 100.0, 0.0)))

    def test_what_is_missing_is_named(self):
        obj, vol = room()
        del obj['barriers.o_window_barrier'], vol['tv_left_hall']
        self.assertEqual(crota.learn(obj, vol), ['barriers.o_window_barrier', 'tv_left_hall'])

    def test_no_place_of_the_game_is_written_down(self):
        text = (BOTS / 'bodylab' / 'crota.py').read_text(encoding='utf-8')
        self.assertNotRegex(text, r'\(-?\d{3,}\.\d+, *-?\d{3,}\.\d+, *-?\d{3,}\.\d+\)')

    def test_spawns_and_firing_places_from_the_squad_map(self):
        with tempfile.TemporaryDirectory() as folder:
            f = Path(folder) / 'w.squadmap.json'
            f.write_text(json.dumps({str(0x1_00000007): {'squads': [{'name': 'sq_a', 'spawn': [1, 2, 3]}, {'name': 'sq_b', 'spawn': None}],
                                                        'objectives': [{'name': 'obj_x', 'tasks': [{'areas': [{'centre': [4, 5, 6]}, {'centre': [4, 5, 6]}]}, {'areas': [{'centre': [7, 8, 9]}]}]}]}}),
                         encoding='utf-8')
            self.assertEqual(raid.squad_places(str(f)), {'spawns': {'00000007/sq_a': [1, 2, 3]}, 'stands': {'00000007/obj_x': [[4, 5, 6], [7, 8, 9]]}})
            self.assertEqual(raid.squad_places(str(Path(folder) / 'none.json')), {})


class TheHall(unittest.TestCase):
    """Where a bot that comes back may be put: not behind the bridge's door, which has shut, nor behind a wall that still stands."""

    def raid(self, one, two):
        obj, vol = room()
        obj.update({DOOR: [0.0, 200.0, 0.0], WALLS[0]: [0.0, 240.0, 0.0], WALLS[1]: [0.0, 280.0, 0.0]})
        state = {'phase': crota.HA, 'wipes': 0, 'objects': {n: {'inc': 1, 'dev': v} for n, v in zip(WALLS, (one, two))}}
        r = raid.Raid(brain_stub(), lambda text: None, crota.WORLD, state=lambda: state, places={'objects': obj, 'volumes': vol}, names={})
        r.read(100.0)
        r.on, r.part, r.now = True, (crota.HA, 0), 100.0
        return r

    def test_a_standing_wall_and_the_shut_door(self):
        for walls, may in (((1.0, 1.0), (False, True, False, False)), ((0.0, 1.0), (False, True, True, False)), ((0.0, 0.0), (False, True, True, True))):
            r = self.raid(*walls)
            with self.subTest(walls=walls):
                self.assertEqual(tuple(r.may_be((0.0, y, 0.0)) for y in (195.0, 215.0, 255.0, 290.0)), may)

    def test_elsewhere_everything_is_as_before(self):
        r = self.raid(1.0, 1.0)
        r.part = ('landing_phase01', 0)
        self.assertTrue(r.may_be((0.0, 195.0, 0.0)))


class Memory:
    """A made-up game: a few tables in a small memory, where goto.py looks for them."""
    SIZE, ENTRIES, THINGS, OBJECTS = 0x400000, 0x10000, 0x100000, 0x200000

    def __init__(self):
        self.m, self.fail = bytearray(self.SIZE), set()

    def read(self, a, n):
        if a < 0 or a + n > self.SIZE or any(f <= a < f + 0x200 for f in self.fail):
            raise OSError('read')
        return bytes(self.m[a:a + n])

    def u(self, a, f):
        return struct.unpack('<' + f, self.read(a, struct.calcsize('<' + f)))[0]

    def put(self, a, f, *v):
        struct.pack_into('<' + f, self.m, a, *v)


class Swords(unittest.TestCase):
    THING = 0x72FB8429

    def setUp(self):
        try:
            import carry
            import goto
        except (ImportError, ValueError, OSError) as exc:
            self.skipTest(f'carry.py does not import here: {exc}')
        for k, v in (('OBJECT_TABLE', 0x100), ('TRANSFORM_BASE', 0x200), ('TRANSFORM_STRIDE', 0x208)):
            p = mock.patch.object(goto, k, v)
            p.start()
            self.addCleanup(p.stop)
        self.p, self.c_ = Memory(), carry
        m = self.p
        m.put(0x108, 'Q', m.ENTRIES), m.put(0x110, 'I', 32), m.put(0x128, 'i', -1), m.put(0x200, 'Q', m.THINGS), m.put(0x208, 'I', 0x100)
        self.hand = self.part(0x89, carry.IN_HAND, 0x1000)
        self.ground = self.part(0x50, carry.ON_GROUND, 0x2000)
        self.part(0x51, carry.PICK_UP, 0x3000)
        self.at = m.THINGS + (self.THING & 0x1FFF) * 0x100
        m.put(self.at + carry.PARENT, 'I', 0xFFFFFFFF), m.put(self.at + carry.AT, '3f', 1.0, 2.0, 3.0)
        m.put(self.ground + 0x30, 'II', 27000, 5), m.put(self.hand + 0x70, 'I', 18000)
        self.c = carry.Carry(types.SimpleNamespace(p=m, base=0))
        self.c._players = lambda: {0x1234: 3}
        self.t = 100.0

    def part(self, i, cls, at):
        m = self.p
        o = m.OBJECTS + at
        m.put(m.ENTRIES + i * 32 + 8, 'q', m.ENTRIES + i * 32 - o), m.put(o + 0x24, 'I', 5 << 13 | i), m.put(o + 0x10, 'I', cls), m.put(o + 0x2C, 'I', self.THING)
        return o

    def run_(self, s):
        out, end = [], self.t + s
        while self.t < end:
            self.c.step(self.t)
            out.append(len(self.c.swords))
            self.t += 0.09
        return out

    def test_it_is_found_and_read(self):
        self.run_(3.0)
        self.assertTrue(self.c.looked)
        s, = self.c.swords
        self.assertEqual((s['thing'], s['by'], s['at'], s['left']), (self.THING, None, (1.0, 2.0, 3.0), 45.0))
        self.p.put(self.at + self.c_.PARENT, 'I', 0x1234)
        self.run_(0.2)
        s, = self.c.swords
        self.assertEqual((s['by'], s['left']), (3, 30.0), 'in the hand of player 3, by the count of the hand')

    def test_a_read_that_fails_does_not_make_it_gone(self):
        self.run_(3.0)
        self.p.fail.add(self.hand)
        self.assertEqual(set(self.run_(0.6)), {1}, 'half a second without it: it still lies there')
        self.assertIn(0, self.run_(2.0), 'and for longer: it is gone')
        self.p.fail.clear()
        self.assertEqual(self.run_(3.0)[-1], 1, 'and found again')

    def test_what_ended_is_gone(self):
        self.run_(3.0)
        self.p.put(self.hand + 0x24, 'I', 0)
        self.assertEqual(self.run_(3.0)[-1], 0)


class Hands(unittest.TestCase):
    def setUp(self):
        self.said, self.asked = [], []
        self.lies = [{'thing': 9, 'part': 1, 'at': (1.0, 0.0, 0.0), 'by': None, 'left': 40.0}]
        brain = types.SimpleNamespace(eye_h=lambda: 1.6, NAV=None, carried=lambda g, now: types.SimpleNamespace(swords=self.lies, others=[]),
                                      take_up=lambda g, i, s: self.asked.append((i, s['thing'])) or (0, 0, 0))
        self.r = types.SimpleNamespace(B=brain, game=object(), pose={2: (0.0, 0.0, 0.0)}, brains=[], say=self.said.append, way=lambda a, b: raid.d2(a, b), enemies=lambda: [],
                                       level=lambda a, b: True)
        self.h = hands.Hands(self.r)
        self.b = types.SimpleNamespace(i=2, yaw=0.0, fired_at={}, dmg_pve=[])

    def go(self, start, end, step=0.05):
        out, t = [], start
        while t < end:
            self.h.look(t)
            out.append((t, self.h.work(self.b, (0.0, 0.0, 0.0), t)))
            t += step
        return out

    def test_it_holds_square_and_then_asks_the_game(self):
        self.h.look(10.0)
        self.h.take(2, 'sword', (1.0, 0.0, 0.0), 10.0, thing=9)
        first = [s for _, s in self.go(10.0, 10.5)]
        self.assertTrue(all(s['square'] == 3 for s in first), 'held, without a pause')
        self.assertEqual(self.asked, [], 'not before a player could have it')
        self.go(10.5, 11.0)
        self.assertEqual(self.asked, [(2, 9)])
        self.lies[0] = {**self.lies[0], 'by': 2, 'left': 29.0}
        self.h.look(11.2)
        self.assertEqual(self.h.has[2]['thing'], 9)
        self.assertNotIn(2, self.h.jobs)

    def test_a_gap_in_the_list_is_no_reason_to_let_go_but_another_hand_is(self):
        self.h.look(10.0)
        self.h.take(2, 'sword', (1.0, 0.0, 0.0), 10.0, thing=9)
        self.go(10.0, 10.4)
        kept, self.lies[:] = list(self.lies), []
        self.assertTrue(all(s is not None and s.get('square') for _, s in self.go(10.4, 12.4)), 'two seconds not in the list: it goes on')
        self.lies[:] = [{**kept[0], 'by': 4}]
        steps = self.go(12.4, 13.6)
        self.assertIsNone(steps[-1][1])
        self.assertNotIn(2, self.h.jobs)

    def test_the_blade_strikes_with_the_bumper_first(self):
        him, used = (1.5, 0.0, 0.0), []
        for k in range(400):
            s = self.h.strike(self.b, (0.0, 0.0, 0.0), him, 20.0 + 0.02 * k)
            used.append('hit2' if s.get('hit2') else 'hit' if s.get('hit') else '')
        first = next(u for u in used if u)
        self.assertEqual(first, 'hit2')
        self.assertIn('hit', used, 'four blows that hurt nobody: the other button')
        self.assertLess(used.index('hit2'), used.index('hit'))


class Aim(unittest.TestCase):
    def test_a_known_height_is_never_tried_higher(self):
        try:
            import brain
        except (ImportError, ValueError, OSError) as exc:
            self.skipTest(f'brain.py does not import here: {exc}')
        w = brain.WeakSpot()
        for name, first in brain.WeakSpot.NAMED:
            with self.subTest(name=name):
                got = w.ladder(True, name)
                self.assertEqual(got[0], first)
                self.assertLess(max(got), first + 0.06)
        self.assertEqual(tuple(w.ladder(True, 'somebody else')), brain.WeakSpot.FEET)


if __name__ == '__main__':
    unittest.main()
