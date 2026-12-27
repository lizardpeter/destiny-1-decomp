# SPDX-License-Identifier: GPL-2.0-or-later
"""The running game (build 56578 in the release's emulator, on this PC): what it is doing, sending it to an activity from
orbit, a start point where a zone has none, and the flight.

shadPS4 runs the game's own code natively, so an address in the game is an address in the emulator's process; the emulator's
log names where the program was loaded. The addresses belong to build 56578 and nothing is touched unless the program found
there looks like it (`Client.check`). Four things are ever written:
  * the orbit's wanted activity and goal, exactly the way the release's own `d1-winguest.py launch` does it;
  * the flag with which the game's own "return to orbit" ends, when you pick the next place while you are in one;
  * entries in the game's list of respawn points, while a zone without any is loading;
  * the explorer's own block, which its few lines in the game read once per tick (src/fly.c). They hang on the call at
    0x74C092, sit in the program's unused tail (the place the release's own tools use) and are taken off again at the end.
    On Linux a running program's code is not changed: there these lines come in with the game patch at the start (linux.py) and
    do nothing until the block asks for it.
"""
import ctypes, os, re, struct, time

HERE = os.path.dirname(os.path.abspath(__file__))

# d1-winguest.py (the release's lab tool) names and explains these
MANAGER_PTR, SESSION_STRIDE, INNER_STRIDE, STATE_OFF, PARAMS_OFF, VALID_MASK = 0x26CA4E0, 0x131C8, 0x98E0, 0x8C58, 0x6B38, 0x7F0
ACTIVITY_PARAM, ACTIVITY_ID, GOAL_VALUE, GOAL_IN_WORLD = 0x9B8, 0xEA, 0xE4, 0x24
ORBIT_VTABLE, DEBOUNCE = 0x19474B0, 0x38
# the game's own state machine (0x783AC0): its object holds the number of the state it is in and a handler for every state;
# the names are the game's (table 0x1945340), the ones its log lines "Entering state '...'" show
STATE_PTR, STATE_NOW, STATE_HANDLERS, STATE_NAMES, STATES = 0x26CA078, 0x1B0, 0x80, 0x1945340, 38
ORBIT, IN_WORLD = 27, 36
# the in-world state's handler: ticked once, "recall" (set when the button was held long enough, 0x797B73; looked at every tick, 0x797588)
WORLD_VTABLE, WORLD_RUNS, WORLD_RECALL = 0x1945AD0, 0x30, 0x31
# the world the client has loaded: its activity object, and in it the tag of the world's scenario
ACTIVITY_PTR, SCENARIO = 0x26CA088, 0x278
# the list a spawn picks from: respawn points first (those of the player's team), then the zone's own named sets
SPAWNS_PTR, RESPAWN_COUNT, RESPAWN_FIRST, RESPAWN_MAX = 0x25D7678, 0x410, 0x420, 0x40
PLAYER_POOL, PLAYER_UNIT = 0x273EA80, 0x644
# the call the explorer's lines hang on, what it calls, and where in the program's tail they sit
SITE, TARGET, TAIL, TEXT_END, TEXT_PAGE = 0x74C092, 0x914A80, 0x18D7000, 0x18D4394, 0x18D8000
MAGIC = b'D1EXPLOR'
BUILT_IN, BLOCK = os.name != 'nt', 0x2F6B000        # Linux: the lines are in from the start, their block in the free end of the program's data
TEAMS = (-1, 0, 1, 2, 3)


class GameError(Exception):
    pass


class Proc:
    """Another process's memory (Windows)."""

    def __init__(self, pid):
        from ctypes import wintypes as wt
        self.wt, self.pid = wt, pid
        k = self.k = ctypes.WinDLL('kernel32', use_last_error=True)
        k.OpenProcess.restype = wt.HANDLE
        k.OpenProcess.argtypes = [wt.DWORD, wt.BOOL, wt.DWORD]
        for f in (k.ReadProcessMemory, k.WriteProcessMemory):
            f.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
        k.VirtualProtectEx.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_size_t, wt.DWORD, ctypes.POINTER(wt.DWORD)]
        k.VirtualAllocEx.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_size_t, wt.DWORD, wt.DWORD]
        k.VirtualAllocEx.restype = ctypes.c_void_p
        k.FlushInstructionCache.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_size_t]
        k.WaitForSingleObject.argtypes = [wt.HANDLE, wt.DWORD]
        k.CloseHandle.argtypes = [wt.HANDLE]
        self.nt = ctypes.WinDLL('ntdll')
        for f in (self.nt.NtSuspendProcess, self.nt.NtResumeProcess):
            f.argtypes = [wt.HANDLE]
        # memory operation / read / write, query, suspend and resume, synchronize
        self.h = k.OpenProcess(0x0008 | 0x0010 | 0x0020 | 0x0400 | 0x0800 | 0x00100000, False, pid)
        if not self.h:
            raise GameError(f'the game cannot be opened (error {ctypes.get_last_error()})')

    def close(self):
        if self.h:
            self.k.CloseHandle(self.h)
            self.h = None

    def alive(self):
        return bool(self.h) and self.k.WaitForSingleObject(self.h, 0) == 0x102

    def read(self, at, n):
        buf, got = ctypes.create_string_buffer(n), ctypes.c_size_t()
        if not self.k.ReadProcessMemory(self.h, ctypes.c_void_p(at), buf, n, ctypes.byref(got)) or got.value != n:
            raise GameError(f'reading {n} bytes at {at:#x} failed')
        return buf.raw

    def write(self, at, data):
        got = ctypes.c_size_t()
        if not self.k.WriteProcessMemory(self.h, ctypes.c_void_p(at), bytes(data), len(data), ctypes.byref(got)) or got.value != len(data):
            raise GameError(f'writing {len(data)} bytes at {at:#x} failed')

    def u(self, at, fmt):
        return struct.unpack('<' + fmt, self.read(at, struct.calcsize('<' + fmt)))[0]

    def alloc(self, n):
        a = self.k.VirtualAllocEx(self.h, None, n, 0x3000, 0x04)
        if not a:
            raise GameError(f'no memory in the game (error {ctypes.get_last_error()})')
        return a

    def write_code(self, at, data, stop=True):
        """Bytes into the program's code: the whole process stands still meanwhile, as the release's own tools do it."""
        old = self.wt.DWORD()
        if stop and self.nt.NtSuspendProcess(self.h):
            raise GameError('the game could not be paused for a change')
        try:
            if not self.k.VirtualProtectEx(self.h, ctypes.c_void_p(at), len(data), 0x40, ctypes.byref(old)):
                raise GameError(f'the code at {at:#x} is locked (error {ctypes.get_last_error()})')
            self.write(at, data)
            self.k.VirtualProtectEx(self.h, ctypes.c_void_p(at), len(data), old.value, ctypes.byref(self.wt.DWORD()))
            self.k.FlushInstructionCache(self.h, ctypes.c_void_p(at), len(data))
        finally:
            if stop:
                self.nt.NtResumeProcess(self.h)


def processes():
    """{pid: file name} of what runs on this PC."""
    from ctypes import wintypes as wt

    class Entry(ctypes.Structure):
        _fields_ = [('size', wt.DWORD), ('usage', wt.DWORD), ('pid', wt.DWORD), ('heap', ctypes.c_size_t), ('module', wt.DWORD), ('threads', wt.DWORD),
                    ('parent', wt.DWORD), ('base', ctypes.c_long), ('flags', wt.DWORD), ('name', wt.WCHAR * 260)]
    k = ctypes.WinDLL('kernel32', use_last_error=True)
    k.CreateToolhelp32Snapshot.restype = wt.HANDLE
    k.Process32FirstW.argtypes = k.Process32NextW.argtypes = [wt.HANDLE, ctypes.POINTER(Entry)]
    k.CloseHandle.argtypes = [wt.HANDLE]
    snap = k.CreateToolhelp32Snapshot(2, 0)
    out, e = {}, Entry()
    e.size = ctypes.sizeof(Entry)
    ok = k.Process32FirstW(snap, ctypes.byref(e))
    while ok:
        out[e.pid] = e.name
        ok = k.Process32NextW(snap, ctypes.byref(e))
    k.CloseHandle(snap)
    return out


def running(names=('shadps4', 'd1-activity-host', 'd1-responder')):
    return [pid for pid, name in processes().items() if name.lower().removesuffix('.exe') in names]


def environment(pid):
    """The environment one of your programs was started with, {} when it cannot be read. It says which way to play a running game is."""
    from ctypes import wintypes as wt
    k, nt = ctypes.WinDLL('kernel32', use_last_error=True), ctypes.WinDLL('ntdll')
    k.OpenProcess.restype, k.OpenProcess.argtypes = wt.HANDLE, [wt.DWORD, wt.BOOL, wt.DWORD]
    k.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
    k.CloseHandle.argtypes = [wt.HANDLE]
    nt.NtQueryInformationProcess.argtypes = [wt.HANDLE, ctypes.c_int, ctypes.c_void_p, wt.ULONG, ctypes.c_void_p]
    h = k.OpenProcess(0x0400 | 0x0010, False, pid)
    if not h:
        return {}

    def read(at, n):
        buf, got = ctypes.create_string_buffer(n), ctypes.c_size_t()
        k.ReadProcessMemory(h, ctypes.c_void_p(at), buf, n, ctypes.byref(got))
        return buf.raw[:got.value]
    try:
        basic = (ctypes.c_size_t * 6)()                                    # PROCESS_BASIC_INFORMATION: [1] the process block
        if nt.NtQueryInformationProcess(h, 0, basic, ctypes.sizeof(basic), None):
            return {}
        parameters = struct.unpack('<Q', read(basic[1] + 0x20, 8))[0]      # what it was started with; the environment is at +0x80
        at, text = struct.unpack('<Q', read(parameters + 0x80, 8))[0], b''
        while len(text) < 0x40000:                                         # a page at a time: the last one may be the end of its memory
            more = read(at + len(text), 0x1000 - (at + len(text)) % 0x1000)
            text += more
            if not more or b'\0\0\0\0' in text:
                break
        lines = text.decode('utf-16-le', 'replace').split('\0\0')[0].split('\0')
        return dict(l.split('=', 1) for l in lines if '=' in l[1:])
    except struct.error:
        return {}
    finally:
        k.CloseHandle(h)


def ask_to_close(rel):
    """Closes the game's window, as its own X does; the release then ends its servers by itself. False when there is no window."""
    from ctypes import wintypes as wt
    u, pids, found = ctypes.WinDLL('user32', use_last_error=True), set(running(('shadps4',))), []
    each = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)

    def look(hwnd, _):
        pid = wt.DWORD()
        u.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
        if pid.value in pids and u.IsWindowVisible(hwnd) and not u.GetWindow(hwnd, 4):       # 4: its owner
            found.append(hwnd)
        return True
    u.GetWindowThreadProcessId.argtypes = [wt.HWND, ctypes.POINTER(wt.DWORD)]
    u.GetWindow.restype, u.GetWindow.argtypes, u.IsWindowVisible.argtypes = wt.HWND, [wt.HWND, wt.UINT], [wt.HWND]
    u.EnumWindows.argtypes, u.PostMessageW.argtypes = [each, wt.LPARAM], [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
    u.EnumWindows(each(look), 0)
    for hwnd in found:
        u.PostMessageW(hwnd, 0x10, 0, 0)
    return bool(found)


class Client:
    why, shut = '', False           # what stands in the way of finding the game; is it the system itself?

    def __init__(self, proc, base):
        self.p, self.base = proc, base
        self.block = None            # the explorer's block in the game, once the lines are in
        self._go = 0

    @classmethod
    def find(cls, log):
        """The running game, or None while there is none (yet); `why` then says what is missing."""
        pids = running(('shadps4',))
        cls.why = 'closed' if not pids else 'two emulators are running' if len(pids) > 1 else 'the emulator writes no log'
        if len(pids) != 1 or not os.path.isfile(log):
            return None
        with open(log, 'rb') as f:
            text = f.read(4_000_000).decode('utf-8', 'replace')
        m = re.findall(r'Loading module eboot\.bin to (0x[0-9a-fA-F]+)', text)
        cls.why = 'the emulator has not loaded the game yet'
        if not m:
            return None
        try:
            c = cls(Proc(pids[0]), int(m[-1], 16))
        except GameError as e:
            cls.why, cls.shut = str(e), True
            return None
        cls.shut = False
        cls.why = 'the program it runs is not build 56578'
        try:
            if c.check():
                return c
        except GameError:
            pass
        c.p.close()
        return None

    def check(self):
        """Is this build 56578's program, relocated to `base`?"""
        a, b = self.p.u(self.base + ORBIT_VTABLE, 'Q'), self.p.u(self.base + ORBIT_VTABLE + 0x1000, 'Q')
        return self.base <= a < self.base + TEXT_PAGE and a != b and self.p.read(self.base + SITE, 1) == b'\xe8'

    # -- what the game is doing ---------------------------------------------------------------------------------------
    def state(self):
        """The number of the state the game is in (ORBIT, IN_WORLD, ...), -1 while there is none."""
        m = self.p.u(self.base + STATE_PTR, 'Q')
        n = self.p.u(m + STATE_NOW, 'i') if m else -1
        return n if 0 <= n < STATES else -1

    def state_name(self, n):
        try:
            return self.p.read(self.p.u(self.base + STATE_NAMES + 8 * n, 'Q'), 48).split(b'\0')[0].decode('ascii')
        except (GameError, UnicodeDecodeError):
            return str(n)

    def handler(self, state, vtable):
        """The object of a state (it is always there; `state` says whether the game is in it)."""
        m = self.p.u(self.base + STATE_PTR, 'Q')
        h = self.p.u(m + STATE_HANDLERS + 8 * state, 'Q') if m else 0
        if not h or self.p.u(h, 'Q') != self.base + vtable:
            raise GameError('the game\'s states do not look the way build 56578 has them')
        return h

    def scenario(self):
        """The tag of the world's scenario the client has loaded, or None."""
        o = self.p.u(self.base + ACTIVITY_PTR, 'Q')
        if not o:
            return None
        t = self.p.u(o + SCENARIO, 'I')
        return t if 0x80800000 <= t < 0x81FFFFFF and t != 0x811C9DC5 else None

    def in_world(self):
        """Does the player have a body?"""
        if self.block:
            return self.p.u(self.block + 0x0C, 'I') != 0
        pool = self.p.u(self.base + PLAYER_POOL, 'Q')
        player = pool and self.p.u(pool + 8, 'Q')
        return bool(player) and self.p.u(player + PLAYER_UNIT, 'I') not in (0, 0xFFFFFFFF)

    # -- from orbit into an activity ----------------------------------------------------------------------------------
    def launch(self, activity):
        p = self.p
        if self.state() != ORBIT:
            raise GameError('the game is not in orbit')
        handler = self.handler(ORBIT, ORBIT_VTABLE)
        mgr = p.u(self.base + MANAGER_PTR, 'Q')
        if not mgr or p.read(mgr, 1) == b'\0':
            raise GameError('the game is not ready yet')
        inner = p.u(mgr + 8, 'i') * INNER_STRIDE
        state = p.u(mgr + inner + STATE_OFF, 'I')
        if state > 10 or not VALID_MASK >> state & 1:
            raise GameError('the game is not ready yet (no Guardian chosen?)')
        params = mgr + inner + PARAMS_OFF
        p.write(params + ACTIVITY_PARAM + ACTIVITY_ID, struct.pack('<H', activity))
        p.write(params + GOAL_VALUE, struct.pack('<I', GOAL_IN_WORLD))
        p.write(handler + DEBOUNCE, struct.pack('<Q', 0))

    def recall(self):
        """Back to orbit, the way the game's own "return to orbit" ends."""
        if self.state() != IN_WORLD:
            raise GameError('not in the world')
        h = self.handler(IN_WORLD, WORLD_VTABLE)
        if self.p.read(h + WORLD_RUNS, 1) != b'\1':
            raise GameError('the world has only just begun')
        self.p.write(h + WORLD_RECALL, b'\1')

    # -- a place to start where the zone has none ---------------------------------------------------------------------
    def spawn_points(self):
        s = self.p.u(self.base + SPAWNS_PTR, 'Q')
        n = self.p.u(s + RESPAWN_COUNT, 'i') if s else 0
        return [struct.unpack_from('<8fb', self.p.read(s + RESPAWN_FIRST + 0x30 * i, 0x24)) for i in range(min(max(n, 0), RESPAWN_MAX))]

    def add_spawn(self, at, turn=(0.0, 0.0, 0.0, 1.0)):
        """The place as a respawn point of every team, unless the list has it already. True when something was added."""
        s = self.p.u(self.base + SPAWNS_PTR, 'Q')
        if not s:
            return False
        have = self.spawn_points()
        if any(all(abs(e[4 + i] - at[i]) < 0.01 for i in range(3)) for e in have):
            return False
        n = self.p.u(s + RESPAWN_COUNT, 'i')
        if not 0 <= n <= RESPAWN_MAX - len(TEAMS):
            return False
        data = b''.join(struct.pack('<8fb15x', *turn, *at, 1.0, t) for t in TEAMS)
        self.p.write(s + RESPAWN_FIRST + 0x30 * n, data)
        self.p.write(s + RESPAWN_COUNT, struct.pack('<i', n + len(TEAMS)))
        return True

    # -- the explorer's own lines ---------------------------------------------------------------------------------------
    def _called(self):
        return SITE + 5 + self.p.u(self.base + SITE + 1, 'i')

    def install(self):
        """Hang the lines of src/fly.c on the players' update. Again after a restart of the explorer: take up the old ones."""
        p, base = self.p, self.base
        if BUILT_IN:
            with open(os.path.join(HERE, 'src', 'fly-fixed.hex')) as f:
                code = bytes.fromhex(''.join(f.read().split()))
            if p.read(base + TAIL, len(code)) != code or self._called() != TAIL:
                raise GameError('its lines did not get into the game with the game patch')
            p.write(base + BLOCK, MAGIC)
            self.block = base + BLOCK
            self.off()
            self._go = p.u(self.block + 0x18, 'I')
            return
        with open(os.path.join(HERE, 'src', 'fly.hex')) as f:
            code = bytearray.fromhex(''.join(f.read().split()))
        slots = [code.index(struct.pack('<Q', v)) for v in (0x1111111111111111, 0x2222222222222222, 0x3333333333333333)]
        called = self._called()
        there = p.read(base + TAIL, len(code))
        same = bytearray(there)
        for s in slots:
            same[s:s + 8] = code[s:s + 8]
        if same == code:                                  # ours, from before
            block = struct.unpack_from('<Q', there, slots[0])[0]
            if p.read(block, 8) == MAGIC:
                if called != TAIL:
                    self._hook(TAIL)
                self.block = block
                self.off()
                self._go = p.u(block + 0x18, 'I')
                return
        if any(there):
            raise GameError('something else sits where the flight goes in')
        if p.read(base + SITE, 1) != b'\xe8' or not (called == TARGET or TEXT_END <= called < TEXT_PAGE or 0 < called < TEXT_END):
            raise GameError('the game\'s code does not look the way build 56578 has it')
        block = p.alloc(0x1000)
        p.write(block, MAGIC)
        for s, v in zip(slots, (block, base, base + called)):
            struct.pack_into('<Q', code, s, v)
        p.write_code(base + TAIL, bytes(code))
        self._hook(TAIL)
        self.block = block

    def _hook(self, target):
        self.p.write_code(self.base + SITE + 1, struct.pack('<i', target - (SITE + 5)))

    def remove(self):
        """Take the lines off the call again (they stay behind unused: a tick may just be in them)."""
        if not self.block:
            return
        self.off()
        if self._called() == TAIL and not BUILT_IN:
            with open(os.path.join(HERE, 'src', 'fly.hex')) as f:
                code = bytes.fromhex(''.join(f.read().split()))
            nxt = self.p.u(self.base + TAIL + code.index(struct.pack('<Q', 0x3333333333333333)), 'Q') - self.base
            if 0 < nxt < TEXT_PAGE:
                self._hook(nxt)
        self.block = None

    def off(self):
        if self.block:
            self.p.write(self.block + 0x10, struct.pack('<I', 0))

    def fly(self, on, step):
        self.p.write(self.block + 0x14, struct.pack('<f', step))
        self.p.write(self.block + 0x10, struct.pack('<I', 1 if on else 0))

    def beat(self):
        """The explorer is still there (without it the lines end a flight by themselves after a few seconds)."""
        self.p.write(self.block + 0x78, struct.pack('<I', 1))

    def rise(self, v):
        self.p.write(self.block + 0x74, struct.pack('<f', v))

    def go(self, at):
        """One move of your Guardian, in the next tick, to the place `at` (his feet)."""
        self._go = (self._go + 1) & 0xFFFFFFFF
        self.p.write(self.block + 0x20, struct.pack('<4f', *at, 1.0))
        self.p.write(self.block + 0x18, struct.pack('<I', self._go))

    def seen(self):
        """What the last tick saw: ticks, state (0 nobody, 1 there he is, 2 on a vehicle), his place, his look."""
        b = self.p.read(self.block, 0x80)
        return {'ticks': struct.unpack_from('<I', b, 8)[0], 'state': struct.unpack_from('<I', b, 0xC)[0], 'at': struct.unpack_from('<3f', b, 0x30),
                'look': struct.unpack_from('<3f', b, 0x40), 'time': time.monotonic()}
