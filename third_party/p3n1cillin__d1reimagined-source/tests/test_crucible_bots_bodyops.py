# SPDX-License-Identifier: GPL-2.0-or-later
"""The code bodyops.py puts into the game does what bodyops.c says.

bodyops.py carries bodyops.c compiled. Here both run on the same made-up world, laid out the way the C file reads it (no game, no
emulator, no private input), and must leave it the same, byte for byte. Needs Linux on x86-64 and gcc, and skips without them."""
import ast, ctypes, platform, shutil, struct, subprocess, sys, tempfile, unittest
from pathlib import Path

LAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
READY = sys.platform == 'linux' and platform.machine() == 'x86_64' and shutil.which('gcc')
SIZE = 0x2800000                      # up to the player pool's pointer, and room for what it points at
ROOM = 0x100000                       # where the made-up things lie, far from the tables' own addresses
PUT, SHIFT, SPEED_Z, RESERVE, MAGAZINE, TAKE = 1, 2, 3, 4, 5, 6
THING = 0x72FB8429                    # a made-up weapon that lies on the ground, and one of its parts
PART = 0x4DFA1089


def constants():
    """CODE and ENTRY, read without importing the module (it wants Windows)."""
    out = {}
    for n in ast.parse((LAB / 'bodyops.py').read_text(encoding='utf-8')).body:
        if isinstance(n, ast.Assign) and getattr(n.targets[0], 'id', '') in ('CODE', 'ENTRY'):
            v = n.value
            out[n.targets[0].id] = bytes.fromhex(ast.literal_eval(v.args[0])) if isinstance(v, ast.Call) else ast.literal_eval(v)
    return out['CODE'], out['ENTRY']


@unittest.skipUnless(READY, 'needs Linux on x86-64 and gcc')
class BodyOps(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        libc = ctypes.CDLL(None, use_errno=True)
        libc.mmap.restype = ctypes.c_void_p
        libc.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_long]

        def pages(n, prot):
            at = libc.mmap(None, n, prot, 0x62, -1, 0)              # private, anonymous, below 2 GB (the base goes in as 32 bits)
            if at in (None, ctypes.c_void_p(-1).value):
                raise unittest.SkipTest('no memory below 4 GB to be had here')
            return at
        cls.base = pages(SIZE, 7)                               # (what a take asks of the game stands in there as code, see stand_ins)
        code, entry = constants()
        at = pages(0x1000, 7)
        ctypes.memmove(at, code, len(code))
        cls.tmp = tempfile.TemporaryDirectory()
        so = Path(cls.tmp.name) / 'bodyops.so'
        subprocess.run(['gcc', '-O2', '-fPIC', '-shared', '-fcf-protection=none', '-o', str(so), str(LAB / 'bodyops.c')], check=True)
        fn = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_uint32)
        cls.lib = ctypes.CDLL(str(so))
        cls.run_ = {'the game\'s': fn(at + entry), 'the C file\'s': fn(ctypes.cast(cls.lib.bodyops, ctypes.c_void_p).value)}

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def put(self, at, fmt, *v):
        ctypes.memmove(at, struct.pack('<' + fmt, *v), struct.calcsize('<' + fmt))

    def world(self, change=None):
        """Two players with a body and a gun each. The addresses are the C file's own; what lies there is made up."""
        b, put, src = self.base, self.put, (LAB / 'bodyops.c').read_text(encoding='utf-8')
        ctypes.memset(b, 0, SIZE)
        d = {n: int(v, 16) for _, n, v in (l.split() for l in src.splitlines() if l.startswith('#define') and len(l.split()) == 3)}
        room = b + ROOM
        pool, entries, things, transforms, handles, bodies = (room + 0x10000 * k for k in range(6))
        put(b + d['PLAYER_POOL'], 'Q', pool)
        put(pool + 8, 'Q', pool + 0x100)
        put(b + d['OBJECT_TABLE'] + 8, 'Q', entries)
        put(b + d['OBJECT_TABLE'] + 0x10, 'I', 32)
        put(b + d['OBJECT_TABLE'] + 0x28, 'i', -1)
        put(b + d['TRANSFORM_BASE'], 'Q', transforms)
        put(b + d['TRANSFORM_STRIDE'], 'I', 0x100)
        put(b + d['BODY_HANDLES'], 'Q', handles)
        at = {}
        for p in (0, 1):
            unit, gun, body = (0x20000 * (k + 1) + 10 * p + k + 1 for k in range(3))        # handles; the low 13 bits are the entry's
            for k, h in enumerate((unit, gun, body)):
                o, e = things + 0x3000 * (3 * p + k), entries + (h & 0x1FFF) * 32
                put(e + 8, 'q', e - o)
                put(o + 0x24, 'I', h)
                at[p, k] = o
            put(pool + 0x100 + p * d['PLAYER_STRIDE'] + 0x644, 'I', unit)
            th = 5 + p
            put(at[p, 0] + 0x2C, 'I', th)
            put(at[p, 0] + 0x83C, 'I', gun)
            put(at[p, 1] + 0x2490, '2i', 40 + p, 7 + p)
            put(handles + 4 * th, 'I', body)
            rb = at[p, 'rb'] = bodies + 0x1000 * p
            put(at[p, 2] + 0x2C, 'I', th)
            put(at[p, 2] + 0x180, 'Qi', rb + 0x800, 2)
            put(at[p, 2] + 0x1F0, 'i', 1)
            put(rb + 0x800 + 0x20 + 0x40, 'Q', rb)
            put(rb, 'Q', 0x1234)
            put(rb + 0x10, 'Q', 0x5678)
            put(rb + 0x1C0, '3f', 10.5 + p, -20.25, 3)
            put(rb + 0x230, '3f', 1, 2, 3)
            for off in (0xC0, 0xE0):                               # (its feet are a metre under the middle of its body)
                put(transforms + th * 0x100 + off, '3f', 10.5 + p, -20.25, 2 + (off == 0xC0) / 4)
            at[p, 'T'] = transforms + th * 0x100
        if change:
            change(at)
        return room + 0x80000, at

    def play(self, asks, change=None):
        """The world and the slots after each of the two; equal, or the test fails. Returns [why not per ask], and what is where."""
        seen = {}
        for who, run in self.run_.items():
            page, at = self.world(change)
            for n, (what, player, v, gun) in enumerate(asks):
                self.put(page + 0x100 + 32 * n, 'IIIi3II' if what == TAKE else 'IIIi3fI', 1, what, player, 0, *(list(v) + [0, 0, 0])[:3], gun)
            done = run(0, page, self.base)
            self.assertEqual(done, len(asks))
            self.put(page + 0x30, 'Q', 0)                          # its own stack's place, another each time
            seen[who] = ctypes.string_at(self.base, SIZE)
        a, b = seen.values()
        if a != b:
            first = next(i for i in range(SIZE) if a[i] != b[i])
            self.fail(f'{asks}: the two differ first at base+{first:#x}')
        slots = [struct.unpack_from('<IIIi', a, page - self.base + 0x100 + 32 * n) for n in range(len(asks))]
        for state, _, _, why in slots:
            self.assertEqual(state, 3 if why else 2)
        return [s[3] for s in slots], at, lambda p, fmt: struct.unpack_from('<' + fmt, a, p - self.base)

    def test_a_body_is_put_on_its_feet_and_stands_still(self):
        why, at, read = self.play([(PUT, 1, (100, 50, 7), 0)])
        self.assertEqual(why, [0])
        self.assertEqual(read(at[1, 'T'] + 0xE0, '3f'), (100, 50, 7), 'the feet are where they were wanted')
        self.assertEqual(read(at[1, 'rb'] + 0x1C0, '3f'), (100, 50, 8), 'and the middle of the body over them')
        self.assertEqual(read(at[1, 'rb'] + 0x230, '3f'), (0, 0, 0))
        self.assertEqual(read(at[1, 'T'] + 0xC0, '3f'), (100, 50, 7.25))
        self.assertEqual(read(at[0, 'rb'] + 0x1C0, '3f'), (10.5, -20.25, 3), 'the other one stays')

    def test_several_in_one_go(self):
        why, at, read = self.play([(SHIFT, 0, (1, 2, 3), 0), (SPEED_Z, 1, (4.5,), 0), (RESERVE, 0, (99, 120), 0), (MAGAZINE, 1, (30, 28), 0)])
        self.assertEqual(why, [0, 0, 0, 0])
        self.assertEqual(read(at[0, 'rb'] + 0x1C0, '3f'), (11.5, -18.25, 6))
        self.assertEqual(read(at[0, 'rb'] + 0x230, '3f'), (1, 2, 3), 'a shift leaves its speed')
        self.assertEqual(read(at[1, 'rb'] + 0x238, 'f'), (4.5,))
        self.assertEqual((read(at[0, 1] + 0x2490, '2i'), read(at[1, 1] + 0x2490, '2i')), ((120, 7), (41, 28)))

    def test_what_is_not_there_is_left_alone(self):
        for why, ask, change in [
            (1, (PUT, 16, (1, 1, 1), 0), None),
            (2, (PUT, 5, (1, 1, 1), 0), None),
            (4, (RESERVE, 0, (40, 120), 0), None),
            (11, (MAGAZINE, 0, (30, 28), 0x77), None),
            (5, (PUT, 0, (1, 1, 1), 0), lambda at: self.put(at[0, 0] + 0x2C, 'I', 0xFFFFFFFF)),
            (6, (PUT, 0, (1, 1, 1), 0), lambda at: self.put(at[0, 2] + 0x2C, 'I', 9)),
            (7, (PUT, 0, (1, 1, 1), 0), lambda at: self.put(at[0, 2] + 0x220, 'B', 1)),
            (8, (PUT, 0, (1, 1, 1), 0), lambda at: self.put(at[0, 2] + 0x1F0, 'i', 2)),
            (9, (PUT, 0, (1, 1, 1), 0), lambda at: self.put(at[0, 'rb'], 'Q', 0)),
            (10, (7, 0, (1, 1, 1), 0), None),
        ]:
            with self.subTest(why=why):
                got, at, read = self.play([ask], change)
                self.assertEqual(got, [why])
                self.assertEqual(read(at[0, 'rb'] + 0x1C0, '3f'), (10.5, -20.25, 3))
                self.assertEqual(read(at[0, 1] + 0x2490, '2i'), (40, 7))

    def stand_ins(self, at, may=(1, 0), lets=1, held=0xFFFFFFFF, carried=0, system=1, there=True):
        """A weapon on the ground, and stand-ins for the seven functions of the game a take asks: x86 that gives the answers wanted here and writes
        down, at base+0x2700000, what it was asked."""
        b, put, src = self.base, self.put, (LAB / 'bodyops.c').read_text(encoding='utf-8')
        d = {l.split()[1]: int(l.split()[2], 16) for l in src.splitlines() if l.startswith('#define') and len(l.split()) > 2 and l.split()[2].startswith('0x')}
        note, imm, ret = b + 0x2700000, lambda v: struct.pack('<I', v & 0xFFFFFFFF), b'\xc3'
        answer = lambda v: b'\xb8' + imm(v) + ret                                      # mov eax, v; ret
        keep = lambda n, reg: b'\x89' + bytes([4 | reg << 3]) + b'\x25' + imm(note + 4 * n)   # mov [note + 4n], reg (0 eax, 1 ecx, 2 edx, 6 esi, 7 edi)
        code = {
            'MAY_PICK_UP': keep(0, 7) + keep(1, 6) + keep(2, 2) + b'\x66\xc7\x01' + bytes(may) + answer(lets),
            'HELD_THING': answer(held),
            'CARRIED': keep(3, 7) + answer(carried),
            'LET_GO': keep(4, 7) + keep(5, 6) + ret,
            'UNIT_THING': keep(6, 7) + answer(0x5FFB8017),
            'ACTIONS_OF': keep(7, 7) + b'\xc7\x06' + imm(0x1234) + answer(system),                                       # mov dword [rsi], 0x1234
            'ASK_FOR': b''.join(b'\x8b' + bytes([0x40 | 6]) + bytes([4 * k]) + keep(8 + k, 0) for k in range(3))             # mov eax, [rsi + 4k]
                       + b'\x8b\x02' + keep(11, 0) + b'\x8b\x07' + keep(12, 0) + answer(0xABCD)}                           # [rdx], [rdi]
        for name, x86 in code.items():
            ctypes.memmove(b + d[name], x86, len(x86))
        room = b + ROOM + 0x90000
        put(b + d['PICK_UP_WORD'], 'Q', room)
        put(room, 'I', 0x55AA)
        entries = b + ROOM + 0x10000
        put(entries + (PART & 0x1FFF) * 32 + 8, 'q', entries + (PART & 0x1FFF) * 32 - (room + 0x100))
        put(room + 0x100 + 0x24, 'I', PART)
        put(room + 0x100 + 0x2C, 'I', THING)
        if there:
            put(b + d['ACTIVE_THINGS'] + 4 * (THING >> 5 & 0xFF), 'I', 1 << (THING & 31))
        self.note = note

    def test_a_weapon_is_asked_for_as_the_game_does_for_a_player(self):
        for may, kind in (((1, 0), 3), ((1, 1), 3), ((0, 1), 4)):
            with self.subTest(may=may):
                why, at, read = self.play([(TAKE, 1, (PART,), THING)], lambda at: self.stand_ins(at, may))
                self.assertEqual(why, [0])
                unit = read(at[1, 0] + 0x24, 'I')[0]
                self.assertEqual(read(self.note, '3I'), (unit, THING, 0xFFFFFFFF), 'may this unit have it?')
                self.assertEqual(read(self.note + 24, '2I'), (1, 0x5FFB8017), 'the action system of the thing its unit is')
                self.assertEqual(read(self.note + 32, '5I'), (0x26, THING, kind, 0x55AA, 0x1234), 'the pick-up, of this weapon, sent there')

    def test_a_relic_in_its_hands_is_put_away_first(self):
        why, at, read = self.play([(TAKE, 0, (PART,), THING)], lambda at: self.stand_ins(at, (0, 1), held=0x777, carried=1))
        self.assertEqual(why, [0])
        self.assertEqual(read(self.note + 12, '3I'), (0x777, read(at[0, 0] + 0x24, 'I')[0], 3))
        self.assertEqual(read(self.note + 40, 'I'), (3,), 'its hands are free: as if it held nothing')

    def test_nothing_is_asked_for_that_it_may_not_have(self):
        for why, more in [(12, {'there': False}), (13, {'lets': 0}), (13, {'may': (0, 0)}), (14, {'system': 0})]:
            with self.subTest(why=why, **more):
                got, at, read = self.play([(TAKE, 1, (PART,), THING)], lambda at: self.stand_ins(at, **more))
                self.assertEqual(got, [why])
                self.assertEqual(read(self.note + 32, 'I'), (0,), 'no request went out')
        got, at, read = self.play([(TAKE, 1, (PART,), THING + 0x2000)], lambda at: self.stand_ins(at))
        self.assertEqual(got, [12], 'another thing has its place now')


if __name__ == '__main__':
    unittest.main()
