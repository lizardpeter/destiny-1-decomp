# SPDX-License-Identifier: GPL-2.0-or-later
"""Bots every player sees (lab/crucible-bots/bodylab/together.py): what is put into the game, and what the game makes of it.

The second half runs the game's own session code (56578) on made-up sessions, in a process of its own: a console with a friend
puts bots on its list, and the friend and somebody who joins later are sent it as the game sends it. It needs the player's own
executable (D1_EBOOT, the plain ELF) on Linux x86-64."""
import ctypes as C
import os
import platform
import re
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'lab' / 'crucible-bots' / 'bodylab'))
import together  # noqa: E402

NATIVE = sys.platform == 'linux' and platform.machine() == 'x86_64'
HOST, FRIEND = 0, 1


class Pieces(unittest.TestCase):
    def test_the_servers_and_the_tool_agree_on_who_the_bots_are(self):
        text = (ROOT / 'ps4/d1-server/crates/d1-mp/src/identity.rs').read_text(encoding='utf-8')
        first = re.search(r'pub fn bot_ids.*?\[(0x[^\]]+)\]', text, re.S)[1]
        self.assertEqual(together.bot_ids(0), tuple(int(x.replace('_', ''), 16) for x in first.split(',')))
        self.assertEqual(together.bot_ids(3)[0] - together.bot_ids(0)[0], 3 << 16)

    def test_the_order_and_its_answer(self):
        page = bytearray(together.order(0x400000, together.ADD, 2))
        self.assertEqual(struct.unpack_from('<QII', page), (0x400000, together.ADD, 2))
        self.assertEqual(struct.unpack_from('<3Q', page, 32 + 4 * together.MOST), together.bot_ids(0))
        struct.pack_into('<iIii', page, 16, 0, 0b1101, 0, 0)
        struct.pack_into('<2i', page, 32, 2, 3)
        self.assertEqual(together.answer(bytes(page)), {'why': 0, 'players': 0b1101, 'console': 0, 'me': 0, 'bots': [2, 3]})

    def test_the_code_is_the_source_compiled(self):
        """Where the compiler is the one it was built with; another one writes the same thing in other words."""
        gcc = subprocess.run(['sh', '-c', 'gcc -dumpfullversion && objcopy --version'], capture_output=True, text=True) if NATIVE else None
        if not gcc or gcc.returncode or not gcc.stdout.startswith('13.3.0'):
            self.skipTest('needs gcc 13.3.0 on Linux x86-64')
        with tempfile.TemporaryDirectory() as tmp:
            obj, out = os.path.join(tmp, 't.o'), os.path.join(tmp, 't.bin')
            subprocess.run(['gcc', '-O2', '-fPIC', '-ffreestanding', '-fno-stack-protector', '-mno-red-zone', '-fcf-protection=none', '-c',
                            str(ROOT / 'lab/crucible-bots/bodylab/together.c'), '-o', obj], check=True)
            subprocess.run(['objcopy', '-O', 'binary', '-j', '.text', obj, out], check=True)
            self.assertEqual(Path(out).read_bytes(), together.CODE)

    def test_the_calls_go_through_the_padding_to_our_code(self):
        for fifth, move in ((True, b'\x49\xb8'), (False, b'\x48\xb9')):
            way = together.way(0x7000, 0x8000, fifth)
            self.assertEqual((way[:2], way[10:12], way[20:]), (move, b'\x48\xb8', b'\xff\xe0'))
            self.assertEqual((struct.unpack_from('<Q', way, 2)[0], struct.unpack_from('<Q', way, 12)[0]), (0x8000, 0x7000))
        for site in together.SITES:
            self.assertEqual(site + 5 + struct.unpack('<i', together.call_to(site, together.TRAMP)[1:])[0], together.TRAMP)

    def test_the_server_has_the_order_before_the_game(self):
        with tempfile.TemporaryDirectory() as tmp:
            control, naps = os.path.join(tmp, 'control'), []

            def nap(seconds):
                naps.append(seconds)
                if len(naps) == 3:
                    self.assertEqual(Path(control).read_text(encoding='utf-8'), 'fireteam-bots 2\n')
                    os.remove(control)
            with mock.patch.object(together.time, 'sleep', nap):
                together.tell_host(control, 2)
            self.assertEqual(len(naps), 4)
            with mock.patch.object(together.time, 'sleep', lambda s: None), self.assertRaises(OSError):
                together.tell_host(control, 2, wait=0)


    def told(self, count, players, listed):
        """What play_along tells the server and asks of the game, with `players` on the session's list, the bots `listed` among them."""
        seats, asked = [], []

        class Fake:
            def __init__(self, *a):
                pass

            def ask(self, what, n=0):
                asked.append(n)
                return {'why': 0, 'players': players, 'console': 0, 'me': 0, 'bots': listed if what == together.LOOK else []}
        with mock.patch.multiple(together, Together=Fake, let_in=lambda g: None, guards=lambda g, s: None,
                                 tell_host=lambda c, n: seats.append(n)), \
                mock.patch.object(together.phantom, 'players', lambda g: {'players': []}):
            together.play_along(None, 'control', count, say=lambda s: None, wait=0)
        return seats, asked[-1]

    def test_the_server_is_told_the_seats_people_and_bots(self):
        self.assertEqual(self.told(3, 0b0111, [2]), ([5], 3))

    def test_no_more_bots_than_the_game_can_be_given(self):
        self.assertEqual(self.told(15, 0b1, []), ([1 + together.MANY], together.MANY))

    @unittest.skipUnless(NATIVE, 'needs Linux x86-64')
    def test_a_bot_is_of_another_machine_in_the_game_that_plays_it(self):
        libc = C.CDLL(None)
        libc.mmap.restype, libc.mmap.argtypes = C.c_void_p, [C.c_void_p, C.c_size_t, C.c_int, C.c_int, C.c_int, C.c_long]
        code = libc.mmap(None, 0x2000, 7, 0x22, -1, 0)
        C.memmove(code, together.CODE, len(together.CODE))
        seen = []
        kind = C.CFUNCTYPE(C.c_int, C.c_uint, C.c_void_p, C.c_uint)
        real = kind(lambda index, record, update: seen.append((index, C.string_at(record, 0xE8), update)) or 7)
        enter = C.CFUNCTYPE(C.c_int, C.c_uint, C.c_void_p, C.c_uint, kind)(code + together.ENTER)
        for who in (0x111, together.bot_ids(0)[0], together.bot_ids(1)[0]):
            record = C.create_string_buffer(bytes(range(0x28)) + struct.pack('<Q', who) + bytes(range(0xB8)), 0xE8)
            was = record.raw
            self.assertEqual(enter(3, C.addressof(record), 1, real), 7)
            self.assertEqual(record.raw, was, "the game's own record stays")
        (_, me, _), (_, one, _), (index, two, update) = seen
        self.assertEqual((index, update, me[0x0C:0x14]), (3, 1, bytes(range(0x0C, 0x14))))
        self.assertEqual(len({me[0x0C:0x14], one[0x0C:0x14], two[0x0C:0x14]}), 3)
        self.assertEqual((one[:0x12], one[0x14:0x28]), (me[:0x12], me[0x14:0x28]))


def play():
    """The second half, in a process of its own (`python test_crucible_bots_together.py session EBOOT`): prints one line for each check."""
    raw = Path(sys.argv[2]).read_bytes()
    libc = C.CDLL(None)
    libc.mmap.restype, libc.mmap.argtypes = C.c_void_p, [C.c_void_p, C.c_size_t, C.c_int, C.c_int, C.c_int, C.c_long]
    base, held = libc.mmap(None, 0x3000000, 7, 0x22, -1, 0), []
    phoff, phn = struct.unpack_from('<Q', raw, 0x20)[0], struct.unpack_from('<H', raw, 0x38)[0]
    heads = [struct.unpack_from('<IIQQQQQQ', raw, phoff + 56 * i) for i in range(phn)]
    for kind, _, off, va, _, size, _, _ in heads:
        if kind == 1:
            C.memmove(base + va, raw[off:off + size], size)
    dynamic, lib = (next(h for h in heads if h[0] == k) for k in (2, 0x61000000))
    tags = dict(reversed([struct.unpack_from('<QQ', raw, dynamic[2] + 16 * i) for i in range(dynamic[5] // 16)]))
    for k in range(tags[0x61000031] // 24):
        off, info, add = struct.unpack_from('<QQq', raw, lib[2] + tags[0x6100002F] + 24 * k)
        if info & 0xFFFFFFFF == 8:
            C.memmove(base + off, struct.pack('<Q', base + add), 8)

    def alloc(n):
        held.append(C.create_string_buffer(n + 64))
        return (C.addressof(held[-1]) + 63) & ~63

    def put(at, fmt, *v):
        C.memmove(at, struct.pack(fmt, *v), struct.calcsize(fmt))

    def get(at):
        return struct.unpack('<i', C.string_at(at, 4))[0]

    def call(f, *a, absolute=False):
        return C.CFUNCTYPE(C.c_uint64, *[C.c_uint64] * len(a))((0 if absolute else base) + f)(*[v & 0xFFFFFFFFFFFFFFFF for v in a]) & 0xFFFFFFFF

    def gives(f, v):  # that function only returns v here
        C.memmove(base + f, b'\x48\xb8' + struct.pack('<Q', v) + b'\xc3', 11)

    for f, name in ((0x12AA7C0, 'memcpy'), (0x12AA980, 'memset'), (0x12AA820, 'memcmp'), (0x12AABC0, 'strncpy')):
        C.memmove(base + f, b'\x48\xb8' + struct.pack('<Q', C.cast(getattr(libc, name), C.c_void_p).value) + b'\xff\xe0', 12)
    put(base + 0x1A1F100, '<Q', alloc(64))          # the stack guard
    put(base + 0x28A3560, '<Q', alloc(0x8000))      # the platform's sessions: none
    put(base + 0x282DB54, '<i', 1)                  # the width of a seat in the message, as 0xB3856A sets it
    # Not part of this: the log, the platform's session, voices and names, connections; one address and one structure of the
    # message whose tables the game builds when it starts.
    for f in (0xE4D70, 0x12AA7D0, 0xB69140, 0x6E9350, 0xB823A0, 0xB84ED0, 0xB80C00, 0xB7FF60, 0x694D0, 0x2E9260, 0x2E8D00, 0xB73600, 0xB73B10, 0x2EA6A0,
              0xB67030, 0x260EC0):
        gives(f, 0)
    for f in (0xB804F0, 0x2C9A80, 0x2C9A90):
        gives(f, 1)
    for f in (0x34E3C0, 0x68570):
        gives(f, alloc(0x1000))

    # Where the game says that the checksum is not the message's (0xB849E2: is that logged?), it says so to us.
    wrong = alloc(64)
    C.memmove(base + 0xB849E2, b'\x48\xb8' + struct.pack('<Q', wrong) + b'\xc6\x00\x01' + b'\x30\xc0', 15)

    def session(local, state):
        s = alloc(0xA000)
        m = s + 0x620
        put(m, '<Qi', s, 0), put(s + 0x8C48, '<i', state), put(s + 0x632C, '<i', local), put(s + 0x9808, '<i', -1)
        for p in range(20):
            put(m + 0x18C + 0x168 * p, '<i', -1), put(m + 0x5D1C + 64 * p, '<ii', -1, -1)
        for p, machine in ((HOST, 0xAAAA), (FRIEND, 0xBBBB)):
            put(m + 0x5C + 0x168 * p, '<i', 10), put(m + 0x160 + 0x168 * p, '<Q', machine)
        put(m + 0x28, '<iI', 2, 0b11)
        return m

    def add(m, console, who):
        t = alloc(0x200)
        put(t, '<Q', who), put(t + 0x80 + 0x68, '<QQ', who + 1, who + 2)
        i = call(0xB82670, m, console, 0, t, t + 0x10, 1, 0, 0, 0, 1)
        call(0xB82B60, m, i, 1, 0, 0x1FF, t + 0x80, 0, 0xFFFFFFFF, t + 0x120)

    def sent(host, known, to, wire):
        """The list goes to `to`, which has `known` of it (0: nothing); over the wire it is packed and unpacked. Do both have the same then?"""
        msg = alloc(0x4000)
        if code:
            call(code + 0x800, host, host + 8, known, msg, absolute=True)
        else:
            call(0xB82FB0, host, host + 8, known, msg)
        if wire:
            stream, buf, out = alloc(0x100), alloc(0x4000), alloc(0x4000)
            call(0x72240, stream, buf, 0x3000), call(0x723B0, stream, 1), call(0xB368C0, stream, 0x3430, msg), call(0x72560, stream, 0)
            stream = alloc(0x100)
            put(stream + 0x14, '<i', 1), call(0x72240, stream, buf, 0x3000), call(0x72400, stream), call(0xB373B0, stream, 0x3430, out)
            msg = out
        put(wrong, '<i', 0)
        call(0xB83C20, to, msg, 0)
        if get(wrong):
            return 'checksum'
        lists = [bytearray(C.string_at(m + 8, 0x2E78)) for m in (host, to)]
        for one in lists:                           # whom the host's seat names is each game's own matter
            one[SEAT:SEAT + 4] = bytes(4)
        return lists[0] == lists[1]

    SEAT, code = 0x18C - 8 + 0x168 * HOST, 0
    host, friend = session(HOST, 7), session(FRIEND, 5)
    add(host, HOST, 0x111), add(host, FRIEND, 0x222)
    print('friend joins', sent(host, 0, friend, False))
    world, code = alloc(0x100000), libc.mmap(None, 0x2000, 7, 0x22, -1, 0)
    C.memmove(code, together.CODE, len(together.CODE))
    way = together.way(code, base + together.MAKE, True)
    C.memmove(code + 0x800, way, len(way))
    put(base + 0x2801518, '<Q', world), gives(0x75F130, host - 0x620)

    def ask(what, count):
        page, blank = alloc(0x1000), together.order(base, what, count)
        C.memmove(page, blank, len(blank))
        call(code + together.ENTRY, 0, page, absolute=True)
        return together.answer(C.string_at(page, len(blank)))

    for what, count in ((together.ADD, 2), (together.ADD, 5), (together.ADD, 9), (together.ADD, 1), (together.ADD, 3), (together.OUT, 0)):
        known = alloc(0x3000)
        C.memmove(known, host + 8, 0x2E78)
        put(host + 0x5D24 + 0x40, '<i', 1)
        got = ask(what, count)
        whole = get(host + 0x5D24 + 0x40) == -1
        if whole:
            friend, known = session(FRIEND, 5), 0
        print('order', what, count, got['why'], len(got['bots']), 'friend', sent(host, known, friend, not whole), 'late', sent(host, 0, session(FRIEND, 5), False),
              'me', get(host + 0x18C + 0x168 * HOST), 'players', bin(get(friend + 0x1C54)).count('1'),
              'controllers', sorted(get(friend + 0x1C5C + 0xE8 * i + 0x18) for i in range(20) if get(friend + 0x1C54) >> i & 1 and get(friend + 0x1C64 + 0xE8 * i) == HOST))
    put(host - 0x620 + 0x8C48, '<i', 5)
    print('not the host', ask(together.ADD, 2)['why'])


class GamesOwnCode(unittest.TestCase):
    def test_every_console_has_the_same_list(self):
        eboot = os.environ.get('D1_EBOOT')
        if not NATIVE or not eboot or not os.path.isfile(eboot):
            self.skipTest('needs the plain 56578 executable (D1_EBOOT) on Linux x86-64')
        with open('/proc/cpuinfo', encoding='utf-8') as f:
            if ' avx ' not in f.read():
                self.skipTest('the game needs a processor with AVX')
        r = subprocess.run([sys.executable, __file__, 'session', eboot], capture_output=True, text=True, timeout=120)
        self.assertEqual(r.returncode, 0, r.stderr[-800:])
        self.assertEqual(r.stdout.split('\n')[:-1], [
            'friend joins True',
            'order 1 2 0 2 friend True late True me 0 players 4 controllers [0, 1, 2]',
            'order 1 5 0 5 friend True late True me 0 players 7 controllers [0, 1, 1, 2, 2, 3]',
            'order 1 9 0 9 friend True late True me 0 players 11 controllers [0, 1, 1, 1, 2, 2, 2, 3, 3, 3]',
            'order 1 1 0 1 friend True late True me 0 players 3 controllers [0, 1]',
            'order 1 3 0 3 friend True late True me 0 players 5 controllers [0, 1, 2, 3]',
            'order 2 0 0 0 friend True late True me 0 players 2 controllers [0]',
            'not the host 2'])


if __name__ == '__main__':
    play() if sys.argv[1:2] == ['session'] else unittest.main()
