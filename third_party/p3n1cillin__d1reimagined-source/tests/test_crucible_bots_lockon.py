# SPDX-License-Identifier: GPL-2.0-or-later
"""The bots' lock-on (godaim.py) goes in behind every cave the action hook has (actions.py), whichever those are.

The hook, its caves and the lock-on are put into a made-up process: a table of written bytes, no game, no emulator, no private input."""
import struct
import sys
import unittest
from pathlib import Path
from unittest import mock

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
BASE = 0x4000000


class Process:
    """Memory that was given out or written; anything else reads as zero."""

    def __init__(self):
        self.h, self.mem, self.top = 1, {}, 0x600000000000

    def alloc(self, size, code=False):
        self.top += 0x10000
        return self.top

    def write(self, at, data):
        self.mem.update((at + k, v) for k, v in enumerate(bytes(data)))

    def read(self, at, n):
        return bytes(self.mem.get(at + k, 0) for k in range(n))

    def u(self, at, fmt='I'):
        return struct.unpack('<' + fmt, self.read(at, struct.calcsize('<' + fmt)))[0]


class LockOn(unittest.TestCase):
    def setUp(self):
        self.process = Process()
        self.process.alloc_ = self.process.alloc = mock.MagicMock(side_effect=self.process.alloc)
        path = mock.patch.object(sys, 'path', [str(BODYLAB), *sys.path])
        path.start()
        self.addCleanup(path.stop)
        try:
            import actions
            import godaim
        except ImportError as missing:
            self.skipTest(f'the bots\' modules do not load here: {missing}')
        self.actions, self.godaim = actions, godaim
        game = mock.MagicMock()
        game.p, game.base = self.process, BASE
        game.g = {'patch_code': lambda p, at, code: p.write(at, code)}
        self.game = game
        self.process.write(BASE + actions.SITE, b'\xe8' + struct.pack('<i', actions.TARGET - (actions.SITE + 5)))

    def follow(self, start, places):
        """The caves in the order the game runs them, from their own jumps (mov rax, address; jmp rax), and where the last one goes."""
        way, at = [], start
        while at in places:
            self.assertNotIn(at, way, 'the chain runs in a circle')
            way.append(at)
            code = self.process.read(at, 0x400)
            ends = [k for k in range(len(code) - 12) if code[k:k + 2] == b'\x48\xb8' and code[k + 10:k + 12] == b'\xff\xe0']
            at = struct.unpack_from('<Q', code, ends[-1] + 2)[0]
        return way, at

    def test_it_runs_last_and_every_other_cave_still_runs(self):
        act = self.actions.Actions(self.game, [1, 2, 3])
        self.assertGreaterEqual(len(act.chain), 3, 'the action, line-of-sight and ray caves at least')
        way, end = self.follow(act.code, set(act.chain))
        self.assertEqual((way, end), (act.chain, BASE + self.actions.TARGET), 'chain names the caves in the order they run')
        act.install()
        lock = self.godaim.GodAim(self.game, act)
        lock.install()
        way, end = self.follow(act.code, {*act.chain, lock.code})
        self.assertEqual((way, end), ([*act.chain, lock.code], BASE + self.actions.TARGET))
        lock.uninstall()
        self.assertEqual(self.follow(act.code, {*act.chain, lock.code}), (act.chain, BASE + self.actions.TARGET))


if __name__ == '__main__':
    unittest.main()
