# SPDX-License-Identifier: GPL-2.0-or-later
"""King's Fall for the crucible bots (lab/crucible-bots/bodylab/oryx.py, hands.py, carry.py, raid/raid_hands.mjs), offline: a made-up hall, made-up
things on the ground, no game, no emulator, no private input. The test of the .mjs file needs node and skips without it."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import types
import unittest

REPO = Path(__file__).resolve().parents[1]
BOTS = REPO / 'lab' / 'crucible-bots'
sys.path.insert(0, str(BOTS / 'bodylab'))
import hands  # noqa: E402
import oryx  # noqa: E402
import raid  # noqa: E402

NODE = shutil.which('node')
RELIC = 77


def hall():
    """The statues round the origin, the way to the left Relics along -x, to the right ones along +x."""
    obj = {oryx.STATUE_WALL: [0.0, -15.0, 0.0], oryx.START_WALL % 0: [-30.0, 0.0, 0.0], oryx.START_WALL % 1: [30.0, 0.0, 0.0], 'gateway.o_core_gateway': [0.0, 40.0, 0.0]}
    for i in range(6):
        obj['epiphany_statue_lock[%d].o_receptacle_end' % i] = [float(i % 3) - 1.0, float(i // 3), 0.0]
        for k in range(4):
            obj[oryx.KEY % (i, k)] = [(-60.0 if k % 2 == 0 else 60.0), float(k), 0.0]
        for n in (0, 1):
            obj[oryx.USE % (i, n)] = [0.0, float(n), 0.0]
    return obj


def game(up, bots=4, held=None, poses=None, places=None):
    state = {'phase': oryx.HALL, 'wipes': 0, 'objects': {n: {'inc': 1, 'up_s': 30.0} for n in up}, 'held': held or {}}
    brain = types.SimpleNamespace(NAV=None, ENEMIES={}, YOU_DOWN={}, YOUR_STEPS=[], HOLD_JOB={}, HOLD_WAIT={}, HOLD_BOXES={}, POSES={}, INVULN=set(),
                                  carried=lambda g, now: None, eye_h=lambda: 1.6, clock=lambda: 0.0, TRACK=None)
    r = raid.Raid(brain, lambda text: None, oryx.WORLD, state=lambda: state, places={'objects': hall() if places is None else places, 'volumes': {}}, names={})
    who = [types.SimpleNamespace(i=i, g=None, los_seen={}, revive_job=lambda: False) for i in range(1, bots + 1)]
    at = {b.i: (float(b.i), -5.0, 0.0) for b in who}
    at.update(poses or {})
    r.brains = who
    if r.obj:    # (brain.py: no places, no raid sense)
        r.tick(who, {0: (0.0, -8.0, 0.0), **at}, 100.0)
    return r


class TheHall(unittest.TestCase):
    def test_one_goes_to_each_side_and_somebody_goes_with_him(self):
        r = game([oryx.KEY % (1, 0), oryx.KEY % (1, 1)])
        fetch = {j['name'] for j in r.mem['fetch'].values()}
        self.assertEqual(fetch, {oryx.KEY % (1, 0), oryx.KEY % (1, 1)})
        mates = [i for i, o in r.orders.items() if 'goes with' in o.get('why', '')]
        self.assertEqual(len(mates), 2)
        self.assertFalse(set(mates) & set(r.mem['fetch']))

    def test_what_you_have_no_bot_goes_for(self):
        r = game([oryx.KEY % (1, 0), oryx.KEY % (1, 1)], held={oryx.KEY % (1, 0): '28d0eaf3abff0000'})
        self.assertEqual({j['name'] for j in r.mem['fetch'].values()}, {oryx.KEY % (1, 1)})

    def test_with_half_a_places_file_they_stay_with_you(self):
        self.assertTrue(game([]).obj)
        for name in ('epiphany_statue_lock[0].o_receptacle_end', oryx.KEY % (1, 3), oryx.USE % (3, 1)):
            some = hall()
            del some[name]
            self.assertEqual(game([], places=some).obj, {}, name)

    def test_the_first_statue_has_two_relics(self):
        some = hall()
        del some[oryx.KEY % (0, 2)], some[oryx.KEY % (0, 3)]
        r = game([oryx.KEY % (0, 0), oryx.KEY % (0, 1), oryx.KEY % (0, 2)], places=some)
        self.assertEqual({j['name'] for j in r.mem['fetch'].values()}, {oryx.KEY % (0, 0), oryx.KEY % (0, 1)})

    def test_no_place_of_the_game_is_written_down(self):
        for name in ('oryx.py', 'hands.py'):
            self.assertNotRegex((BOTS / 'bodylab' / name).read_text(encoding='utf-8'), r'\(-?\d{2,}\.\d+, *-?\d{2,}\.\d+, *-?\d+\.\d+\)')


class Caught(unittest.TestCase):
    """A bot that comes no further leaps along a way it has, in King's Fall only."""

    def step(self, leaps, way):
        flown = []
        h = hands.Hands(types.SimpleNamespace(B=types.SimpleNamespace(NAV=None), game=object(), brains=[], say=lambda text: None, leaps=leaps, floor=lambda p, d=0: p))
        h.fly = lambda b, me, leap, now, on=None: flown.append(leap['to']) or {}
        b, me = types.SimpleNamespace(i=2, yaw=0.0), (0.0, 0.0, 0.0)
        for now in (0.0, hands.CAUGHT_S + 0.1):
            h.paths[2] = {'way': way, 't': now, 'to': (9.0, 0.0, 0.0)}
            h.walk(b, me, (9.0, 0.0, 0.0), now, near=1.0)
        return flown

    def test_only_with_a_way_and_only_there(self):
        self.assertTrue(self.step(True, [(9.0, 0.0, 0.0)]))
        self.assertFalse(self.step(True, []))
        self.assertFalse(self.step(False, [(9.0, 0.0, 0.0)]))


class PickingUp(unittest.TestCase):
    def setUp(self):
        self.asked, self.by = [], None
        brain = types.SimpleNamespace(who_has=lambda g, th: self.by, take_up=lambda g, i, s: self.asked.append((i, s['thing'])) or (0, 0, 0))
        self.h = hands.Hands(types.SimpleNamespace(B=brain, game=object(), brains=[], say=lambda text: None))
        self.h.others = [{'thing': RELIC, 'part': 1, 'at': (1.0, 0.0, 1.0), 'by': None, 'left': None}]
        self.b, self.j = types.SimpleNamespace(i=2), {}

    def grab(self, t):
        return self.h.grab(self.b, self.j, (1.0, 0.0, 1.0), (0.0, 0.0, 0.0), t, 2.7)

    def test_it_holds_square_as_long_as_a_player_and_has_it_when_the_game_says_so(self):
        self.assertFalse(self.grab(10.0))
        self.assertEqual(self.h.presses(self.j, 10.5), {'square': 1})
        self.grab(10.6)
        self.assertEqual(self.asked, [], 'not before a player could have it')
        self.assertFalse(self.grab(11.0), 'asked for, and not in its hands yet')
        self.assertEqual(self.asked, [(2, RELIC)])
        self.by = 2
        self.assertTrue(self.grab(11.2))

    def test_out_of_reach_nothing_is_asked_for(self):
        self.h.others[0]['at'] = (3.5, 0.0, 1.0)
        for t in (10.0, 11.0, 12.0):
            self.assertFalse(self.grab(t))
        self.assertEqual(self.asked, [])


class ItsOwnBody(unittest.TestCase):
    """What lay nearest to a bot was itself: a Guardian's body has a part that counts like a sword's, and hangs on nothing."""
    def test_a_body_is_not_in_the_list_of_what_can_be_taken(self):
        try:
            import carry
        except (ImportError, ValueError, OSError) as exc:
            self.skipTest(f'carry.py does not import here: {exc}')
        c = carry.Carry(types.SimpleNamespace(p=None, base=0))
        c.raw, c.i, c.found = b'', carry.ENTRIES, {5: {'hand': 1}, 6: {'hand': 2, 'pick': 3, 'free': True}, 7: {'pick': 4, 'free': True}, 8: {'pick': 5, 'free': False}}
        c._look, c._now = lambda end: None, lambda now: None
        c.step(1.0)
        self.assertEqual((set(c.known), set(c.free)), ({6}, {7}), 'a sword; a Relic; neither the body nor the gun somebody has')


class FarBelow(unittest.TestCase):
    def test_a_bot_under_everything_is_put_back(self):
        r = game([oryx.KEY % (1, 0)])
        r.B.NAV = types.SimpleNamespace(nm=types.SimpleNamespace(cent=[(0.0, 0.0, 0.0)], islands=[0], polys=[], _grid={}))
        self.assertFalse(r.sunk((0.0, 0.0, -10.0)))
        self.assertTrue(r.sunk((0.0, 0.0, -160.0)))
        self.assertIs(r.catchup(1, (0.0, 0.0, -160.0), 101.0), False, 'whoever falls to his death is given the time')
        self.assertTrue(r.catchup(1, (0.0, 0.0, -160.0), 105.0))


@unittest.skipUnless(NODE, 'node is not installed')
class WhoseItIs(unittest.TestCase):
    def test_a_relic_is_the_bots_who_was_sent_for_it(self):
        with tempfile.TemporaryDirectory() as folder:
            d = Path(folder)
            (d / 'e.json').write_text(json.dumps({'bundles': [{'bundle': 7, 'rows': [{'typeId': 4, 'typeIndex': 3, 'name': 'relic'}]}]}), encoding='utf-8')
            (d / 'p.json').write_text(json.dumps({'objects': {'relic': [0, 0, 0]}}), encoding='utf-8')
            code = f'''import {{ makeHands }} from {json.dumps((BOTS / 'raid' / 'raid_hands.mjs').as_uri())};
const h = makeHands({{ since: 0 }}); h.load("w", {json.dumps(str(d / 'e.json'))}, {json.dumps(str(d / 'p.json'))});
const m = {{ type: "object_held", bundle: 7, type_index: 3, held: true, key: "you" }}, fetch = {{ 5: "relic" }};
const near = h.held(m, {{ world: "w", you: [9, 0, 0], poses: {{ 5: [1, 0, 0] }}, fetch }}).key;
h.held({{ ...m, held: false }}, undefined);
const yours = h.held(m, {{ world: "w", you: [0, 0, 0], poses: {{ 5: [5, 0, 0] }}, fetch }}).key;
const p = {{ world: "w", uses: [[1, 5, "statue"]] }};
console.log(JSON.stringify([near, yours, h.uses(p), h.uses(p)]));'''
            out = subprocess.run([NODE, '--input-type=module', '-e', code], capture_output=True, text=True, timeout=30)
            self.assertEqual(out.returncode, 0, out.stderr)
            key = '0500000000000bcb'
            self.assertEqual(json.loads(out.stdout.strip().splitlines()[-1]), [key, 'you', [{'type': 'interaction', 'names': [], 'key': key}], []])


if __name__ == '__main__':
    unittest.main()
