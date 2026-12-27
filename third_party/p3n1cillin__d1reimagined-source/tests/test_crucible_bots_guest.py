# SPDX-License-Identifier: GPL-2.0-or-later
"""The bots' way into the running game (lab/crucible-bots/bodylab/guest.py), against a small program of our own in the game's place: it holds a made-up
"game" (only the few bytes guest.py recognises it by), runs a function of it in a loop on some threads and sleeps in the kernel on others. No game needed.
With D1_NATIVE_PID set to a running d1native the read-only part is tried on the real program too."""
import contextlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
BOTS = ROOT / 'lab' / 'crucible-bots'
sys.path.insert(0, str(BOTS / 'bodylab'))
import guest  # noqa: E402

STAND_IN = r'''
import ctypes, mmap, os, signal, struct, sys, threading, time
size, shared = 0x1950000, 'shared' in sys.argv
if os.name == 'nt':
    k = ctypes.WinDLL('kernel32'); k.VirtualAlloc.restype = ctypes.c_void_p
    k.VirtualAlloc.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_uint32, ctypes.c_uint32]
    base = k.VirtualAlloc(None, size, 0x3000, 0x40)
    put = lambda at, b: ctypes.memmove(base + at, b, len(b))
else:
    f = open(sys.argv[1], 'w+b'); f.truncate(size)
    w = mmap.mmap(f.fileno(), size)
    put = lambda at, b: w.__setitem__(slice(at, at + len(b)), b)
    # the game's own pages: read and run, not written
    c = ctypes.CDLL(None); c.mmap.restype = ctypes.c_void_p
    c.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_long]
    base = c.mmap(None, size, 5, 1 if shared else 2, f.fileno(), 0)
put(0x74C092, b'\xe8' + struct.pack('<i', 0x914A80 - 0x74C097))
put(0x19474B0, struct.pack('<Q', base + 0x1000))
put(0x1000, b'\xb8\x01\x00\x00\x00\xc3')                 # mov eax, 1; ret
fn = ctypes.CFUNCTYPE(ctypes.c_int)(base + 0x1000)
bad, naps, told = [], [0], [0]
def runs():
    while True:
        if fn() not in (1, 2, 7): bad.append(1)
def sleeps():
    while True:
        t = time.monotonic(); time.sleep(0.01)
        if time.monotonic() - t < 0.0099: bad.append(2)
        naps[0] += 1
if os.name != 'nt':
    signal.signal(signal.SIGALRM, lambda *a: told.__setitem__(0, told[0] + 1)); signal.setitimer(signal.ITIMER_REAL, 0.002, 0.002)
for f_ in (runs, runs, sleeps, sleeps): threading.Thread(target=f_, daemon=True).start()
print(hex(base), flush=True)
for line in sys.stdin: print(fn(), len(bad), naps[0], told[0], flush=True)
'''


@unittest.skipIf(sys.platform == 'darwin', 'macOS lets no ordinary program look into another one: that part has no test')
class StandIn(unittest.TestCase):
    way = 'private'

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.run_ = subprocess.Popen([sys.executable, '-c', STAND_IN, os.path.join(folder.name, 'game'), self.way], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, text=True)
        self.addCleanup(self.close)
        self.at = int(self.run_.stdout.readline(), 16)
        try:
            self.p, self.base = guest.attach(guest.Client(self.run_.pid, sys.executable, False))
        except guest.GuestError as exc:
            self.skipTest(f'no program may look into another one here: {exc}')

    def close(self):
        self.run_.kill()
        self.run_.wait()
        self.run_.stdin.close()
        self.run_.stdout.close()

    def ask(self):
        self.run_.stdin.write('\n')
        self.run_.stdin.flush()
        return [int(v) for v in self.run_.stdout.readline().split()]

    def test_finds_reads_and_says_what_it_cannot(self):
        self.assertEqual(self.base, self.at)
        self.assertEqual(self.p.read(self.base + 0x1000, 6), b'\xb8\x01\0\0\0\xc3')
        with self.assertRaises(OSError):
            self.p.read(8, 4)
        self.assertEqual(self.p.some(8, 4), b'')
        self.assertTrue(any(r.start <= self.base < r.start + r.size for r in self.p.regions()))

    def test_memory_of_our_own_and_a_hook_in_code_that_runs(self):
        self.assertEqual(self.ask()[0], 1)
        data, code = self.p.alloc(0x1000), self.p.alloc(0x1000, code=True)
        self.assertEqual(self.p.read(data, 0x1000), bytes(0x1000))
        self.assertTrue(any(r.start <= data < r.start + r.size for r in self.p.regions(writable=True)))
        self.assertNotEqual(self.p.alloc(0x1000), data)
        # the hook: counts in our page, returns 7
        self.p.write(code, b'\x48\xb8' + struct.pack('<Q', data) + b'\xf0\xff\x00' + b'\xb8\x07\0\0\0\xc3')
        for k in range(40):                                         # in and out, while two threads run through it
            self.p.patch(self.base + 0x1000, b'\x48\xb8' + struct.pack('<Q', code) + b'\xff\xe0')
            self.assertEqual(self.ask()[0], 7)
            self.p.patch(self.base + 0x1000, b'\xb8\x02\0\0\0\xc3' + bytes(6))
            self.assertEqual(self.ask()[0], 2)
        self.assertGreater(self.p.u(data, 'I'), 0)
        a = self.ask()
        time.sleep(0.3)
        b = self.ask()
        self.assertEqual(b[1], 0, 'a call that came back wrong, or a sleep that ended early')
        self.assertGreater(b[2], a[2], 'its sleeping threads go on')
        if os.name != 'nt':
            self.assertGreater(b[3], a[3], 'its signals still arrive')

    def test_standing_still(self):
        data = self.p.alloc(0x1000)
        code = self.p.alloc(0x1000, code=True)
        self.p.write(code, b'\x48\xb8' + struct.pack('<Q', data) + b'\xf0\xff\x00' + b'\xb8\x07\0\0\0\xc3')
        self.p.patch(self.base + 0x1000, b'\x48\xb8' + struct.pack('<Q', code) + b'\xff\xe0')
        with self.p.frozen():
            was = self.p.u(data, 'I')
            time.sleep(0.05)
            self.assertEqual(self.p.u(data, 'I'), was)
        time.sleep(0.05)
        self.assertGreater(self.p.u(data, 'I'), was)

    def test_it_sees_the_game_close(self):
        self.assertTrue(self.p.alive())
        self.assertIsNotNone(guest.usage(self.run_.pid))
        self.assertLess(abs(guest.started(self.run_.pid) - time.time()), 60)
        self.run_.kill()
        self.run_.wait()
        self.assertFalse(self.p.alive())


@unittest.skipIf(os.name == 'nt' or sys.platform == 'darwin', 'how the emulator on Linux may hold the game: pages shared with a file of its own')
class SharedPages(StandIn):
    way = 'shared'


class Names(unittest.TestCase):
    def test_both_clients_and_nothing_else(self):
        for name in ('shadPS4.exe', 'shadPS4', 'shadps4', 'shadPS4.AppImage', 'Shadps4-sdl.AppImage', 'd1native', 'd1native.exe'):
            self.assertTrue(guest.NAMES.fullmatch(name), name)
        for name in ('Destiny.exe', 'python3', 'd1native-emu.sh', 'my-shadps4', 'd1native.old'):
            self.assertFalse(guest.NAMES.fullmatch(name), name)

    def test_the_log_is_the_newest_one_there(self):
        with tempfile.TemporaryDirectory() as t, mock.patch.dict(os.environ, {'XDG_DATA_HOME': t, 'HOME': t}):
            os.environ.pop('D1_SHAD_LOG', None)
            client = guest.Client(0, os.path.join(t, 'bin', 'shadPS4.exe'), False)
            beside, usual = Path(t, 'bin', 'user', 'log', 'shad_log.txt'), Path(t, 'usual.txt')
            self.assertEqual(guest.log_path(None, str(usual)), str(usual))
            beside.parent.mkdir(parents=True)
            usual.write_text('old')
            beside.write_text('new')
            os.utime(usual, (1, 1))
            self.assertEqual(guest.log_path(client, str(usual)), str(beside))
            os.utime(beside, (0, 0))
            self.assertEqual(guest.log_path(client, str(usual)), str(usual))
            with mock.patch.dict(os.environ, {'D1_SHAD_LOG': 'mine'}):
                self.assertEqual(guest.log_path(client, str(usual)), 'mine')

    @unittest.skipIf(os.name == 'nt', 'the run folders of d1-linux.sh and d1-mac.sh')
    def test_the_run_folder_of_the_start_scripts(self):
        import session
        with tempfile.TemporaryDirectory() as t, mock.patch.dict(os.environ, {'D1_DATA': t}):
            os.environ.pop('D1_RUN_STAGING', None)
            for n, run in enumerate(('20260101-000000', '20260102-000000')):
                env = Path(t, 'runs', run, 'profile', 'server.env')
                env.parent.mkdir(parents=True)
                env.write_text(f'D1_AH_CONTROL_FILE={t}/runs/{run}/ah-control.txt\n')
                os.utime(env, (4e9 + n, 4e9 + n))
            run = os.path.join(t, 'runs', '20260102-000000')
            with mock.patch.object(guest, 'find', return_value=None):
                self.assertEqual(session.run_folder(), (run, f'{run}/ah-control.txt'))
            log = Path(t, 'elsewhere', 'runs', '20260103-000000', 'emulator.log')
            log.parent.mkdir(parents=True)
            log.write_text('')
            with mock.patch.dict(os.environ, {'D1_SHAD_LOG': str(log)}):
                self.assertIn(str(log.parents[1]), session.run_roots(), 'where the running game writes to')

    def test_nothing_else_of_the_bots_calls_the_system(self):
        for f in (*BOTS.glob('*/*.py'),):
            if f.name in ('guest.py', 'shot.py', 'sampler.py'):     # (a picture of the window; a finer clock for the sampler's own sleeps: Windows only, and optional)
                continue
            text = f.read_text(encoding='utf-8')
            for word in ('WinDLL', 'windll', 'tasklist', 'taskkill', 'VirtualAllocEx', "'powershell'"):
                self.assertNotIn(word, text, f'{f.name}: that belongs in guest.py')

    def test_the_releases_tool_loads_without_windows(self):
        sys.path.insert(0, str(BOTS / 'unlock'))
        import unlock_crucible
        with contextlib.redirect_stdout(None):
            g = unlock_crucible.load_winguest()
        self.assertIs(g['open_client'], unlock_crucible.open_client)
        self.assertTrue(callable(g['session']) and g['WORLD_POOL'])
        p = mock.MagicMock()
        g['patch_code'](p, 5, b'x')
        p.patch.assert_called_once_with(5, b'x')


@unittest.skipUnless(os.environ.get('D1_NATIVE_PID'), 'D1_NATIVE_PID is not set: no running d1native to look at')
class Native(unittest.TestCase):
    def test_the_real_program(self):
        pid = int(os.environ['D1_NATIVE_PID'])
        p, base = guest.attach(guest.Client(pid, 'd1native', True))
        self.assertEqual(base, guest.NATIVE_BASE)
        self.assertTrue(p.alive())


if __name__ == '__main__':
    unittest.main()
