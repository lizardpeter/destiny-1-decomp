# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: every eboot address in this file is for build 56578 (the 01.33 eboot), the same ones the other files here use.
"""The running game, on every system and in both clients: the only file of the bots that knows which one it is.

  game = find()            the running client (Client), or None
  p, base = attach(game)   its memory (Proc) and where the game's program lies in it
  p.read, p.write, p.u     its memory
  p.alloc(n, code=False)   new memory in it              p.regions(lo, hi, writable)   what is mapped there
  p.patch(addr, data)      code, with the game standing still for the moment            with p.frozen(): ...
  p.alive()                has it been closed?           log_path(game)   the log the game's own lines go to

                emulator (shadPS4)          without it (native/, d1native)
  Windows       kernel32                    kernel32
  Linux         /proc/<pid>/mem, ptrace     /proc/<pid>/mem, ptrace
  macOS         Mach calls                  (there is none)

Both clients run the same program of the game in their own process, so its addresses mean the same; only where it starts differs, and that is
looked for in the memory itself (is_game), not taken from a log.

Linux lets a program look into another one only when it started it (kernel.yama.ptrace_scope = 1, the default of most desktops). What to do then is in
the message. New memory is made by the game's own process there: one of its threads is stopped, makes the mmap call, and gets its registers back.
macOS asks for more (root, and an emulator that allows it); that part has never been run against the game."""
import collections, contextlib, ctypes, os, re, signal, struct, subprocess, sys, time

WINDOWS, MAC = os.name == 'nt', sys.platform == 'darwin'
NAMES = re.compile(r'(shadps4[\w.-]*|d1native)(\.exe)?', re.I)     # (the release puts the native client under the emulator's name)
SITE, TARGETS = 0x74C092, (0x914A80, 0x18D4300, 0x18D4280)          # the call in the simulation tick: as it is, or through one of our own hooks
VTABLE, CODE_END = 0x19474B0, 0x18D8000                             # the orbit handler's vtable (d1-winguest.py's own check) and the end of the code
# Every helper program is started with this: when the one that starts it has no console of its own, Windows opens a window for each, over the game.
NO_WINDOW = {'creationflags': 0x08000000} if WINDOWS else {}
NATIVE_BASE = 0x400000                                              # native/src/loader.c

Client = collections.namedtuple('Client', 'pid exe native')
Region = collections.namedtuple('Region', 'start size writable')


class GuestError(OSError):
    """The game is there, but it cannot be read or changed. The text says what to do."""


# -- which programs run ---------------------------------------------------------------------------------------------------------------------
def _win_exes():
    from ctypes import wintypes as wt
    k32 = _k32()
    size = 4096
    while True:
        ids, used = (wt.DWORD * size)(), wt.DWORD()
        if not k32.K32EnumProcesses(ids, ctypes.sizeof(ids), ctypes.byref(used)):
            return
        if used.value < ctypes.sizeof(ids):
            break
        size *= 2
    for pid in ids[:used.value // 4]:
        h = k32.OpenProcess(0x1000, False, pid)                     # PROCESS_QUERY_LIMITED_INFORMATION
        if h:
            name, n = ctypes.create_unicode_buffer(32768), wt.DWORD(32768)
            if k32.QueryFullProcessImageNameW(h, 0, name, ctypes.byref(n)):
                yield pid, name.value
            k32.CloseHandle(h)


def _linux_exes():
    for pid in filter(str.isdigit, os.listdir('/proc')):
        try:
            yield int(pid), os.readlink(f'/proc/{pid}/exe').removesuffix(' (deleted)')
        except OSError:
            continue


def _mac_exes():
    r = subprocess.run(['ps', '-axo', 'pid=,comm='], capture_output=True, text=True, timeout=20, **NO_WINDOW)
    for line in r.stdout.splitlines():
        pid, _, exe = line.strip().partition(' ')
        if pid.isdigit():
            yield int(pid), exe.strip()


def clients():
    """Every running client. (An AppImage is two programs, its starter and the emulator in it: attach() finds out which one has the game.)"""
    out = []
    for pid, exe in (_win_exes if WINDOWS else _mac_exes if MAC else _linux_exes)():
        folder, name = os.path.split(exe)
        if NAMES.fullmatch(name):
            out.append(Client(pid, exe, name.lower().startswith('d1native') or os.path.basename(folder).lower() == 'native'))
    return out


def find():
    got = clients()
    return max(got, key=lambda c: c.pid) if got else None


def processes():
    """[(pid, command line, start in seconds since 1970)] of this user's Python programs, so that a brain run left over from an earlier game is found."""
    out = []
    try:
        if WINDOWS:
            ps = ("Get-CimInstance Win32_Process -Filter \"Name like 'py%'\" | ForEach-Object { "
                  "'{0} {1} {2}' -f $_.ProcessId, ([DateTimeOffset]$_.CreationDate).ToUnixTimeMilliseconds(), $_.CommandLine }")
            r = subprocess.run(['powershell', '-NoProfile', '-Command', ps], capture_output=True, text=True, errors='replace', timeout=20, **NO_WINDOW)
            for line in r.stdout.splitlines():
                a = line.split(' ', 2)
                if len(a) == 3 and a[0].isdigit() and a[1].isdigit():
                    out.append((int(a[0]), a[2], int(a[1]) / 1000))
        elif MAC:
            r = subprocess.run(['ps', '-xo', 'pid=,etime=,command='], capture_output=True, text=True, timeout=20, **NO_WINDOW)
            for line in r.stdout.splitlines():
                a = line.split(None, 2)
                if len(a) == 3 and 'python' in a[2].lower():
                    days, _, clock = a[1].rpartition('-')
                    secs = sum(int(v) * 60 ** k for k, v in enumerate(reversed(clock.split(':'))))
                    out.append((int(a[0]), a[2], time.time() - secs - 86400 * int(days or 0)))
        else:
            for pid, exe in _linux_exes():
                if os.path.basename(exe).startswith('py'):
                    with contextlib.suppress(OSError):
                        with open(f'/proc/{pid}/cmdline', 'rb') as f:
                            out.append((pid, f.read().replace(b'\0', b' ').decode('utf-8', 'replace').strip(), started(pid)))
    except (OSError, subprocess.SubprocessError):
        pass
    return out


def started(pid):
    """When that program was started, in seconds since 1970, or None when it is not there."""
    try:
        if WINDOWS:
            from ctypes import wintypes as wt
            k32 = _k32()
            h = k32.OpenProcess(0x1000, False, pid)
            if not h:
                return None
            t = [wt.FILETIME() for _ in range(4)]
            ok = k32.GetProcessTimes(h, *map(ctypes.byref, t))
            k32.CloseHandle(h)
            return ((t[0].dwHighDateTime << 32) | t[0].dwLowDateTime) / 1e7 - 11644473600 if ok else None
        if MAC:
            return next((s for q, _, s in processes() if q == pid), None)
        with open(f'/proc/{pid}/stat', encoding='utf-8', errors='replace') as f:
            ticks = int(f.read().rpartition(')')[2].split()[19])
        with open('/proc/stat', encoding='utf-8') as f:
            boot = next(int(line.split()[1]) for line in f if line.startswith('btime'))
        return boot + ticks / os.sysconf('SC_CLK_TCK')
    except (OSError, ValueError, IndexError, StopIteration):
        return None


def end(pid):
    """End one program and what it started (only ever one of our own brain runs)."""
    if WINDOWS:
        subprocess.run(['taskkill', '/PID', str(pid), '/T', '/F'], capture_output=True, **NO_WINDOW)
    else:
        with contextlib.suppress(OSError):
            os.kill(pid, signal.SIGTERM)


def usage(pid):
    """(bytes read from disk, seconds of CPU) of that program so far, or None. (macOS does not say how much was read: 0.)"""
    try:
        if WINDOWS:
            from ctypes import wintypes as wt
            k32 = _k32()
            h = k32.OpenProcess(0x1000, False, pid)
            if not h:
                return None
            io, t = (ctypes.c_ulonglong * 6)(), [wt.FILETIME() for _ in range(4)]
            ok = k32.GetProcessIoCounters(h, ctypes.byref(io)) and k32.GetProcessTimes(h, *map(ctypes.byref, t))
            k32.CloseHandle(h)
            return (io[3], sum(((x.dwHighDateTime << 32) | x.dwLowDateTime) / 1e7 for x in t[2:])) if ok else None
        if MAC:
            r = subprocess.run(['ps', '-o', 'time=', '-p', str(pid)], capture_output=True, text=True, timeout=20, **NO_WINDOW)
            return (0, sum(float(v) * 60 ** k for k, v in enumerate(reversed(r.stdout.strip().split(':'))))) if r.stdout.strip() else None
        with open(f'/proc/{pid}/stat', encoding='utf-8', errors='replace') as f:
            a = f.read().rpartition(')')[2].split()
        with open(f'/proc/{pid}/io', encoding='utf-8') as f:
            read = next(int(line.split()[1]) for line in f if line.startswith('rchar'))
        return read, (int(a[11]) + int(a[12])) / os.sysconf('SC_CLK_TCK')
    except (OSError, ValueError, IndexError, StopIteration):
        return None


def log_path(client=None, usual=None):
    """The file the game's own lines go to ("Entering state ..."): D1_SHAD_LOG when it is set; else the newest of what the client may be writing: what its
    output was sent to (d1-linux.sh and d1native: the run folder's emulator.log), the user folder beside it, the emulator's own one."""
    if os.environ.get('D1_SHAD_LOG'):
        return os.environ['D1_SHAD_LOG']
    look, tail = [], os.path.join('user', 'log', 'shad_log.txt')
    if client:
        look.append(os.path.join(os.path.dirname(client.exe), tail))
        if not WINDOWS and not MAC:
            for fd in (1, 2):
                with contextlib.suppress(OSError):
                    look.append(os.readlink(f'/proc/{client.pid}/fd/{fd}'))
    if usual:
        look.append(usual)
    if MAC:
        look.append(os.path.expanduser('~/Library/Application Support/shadPS4/log/shad_log.txt'))
    elif not WINDOWS:
        look.append(os.path.join(os.environ.get('XDG_DATA_HOME') or os.path.expanduser('~/.local/share'), 'shadPS4', 'log', 'shad_log.txt'))
    there = [f for f in look if os.path.isfile(f)]
    return max(there, key=os.path.getmtime) if there else (usual or look[0] if look else tail)


# -- the game in it ----------------------------------------------------------------------------------------------------------------------------
def is_game(p, base):
    """Does the game's program (build 56578) start there? The simulation tick's call goes where it should, and the vtable's first slot is code of the same
    program: 0 cannot pass, nor another build."""
    try:
        call = p.read(base + SITE, 5)
        slot = p.u(base + VTABLE, 'Q')
    except (OSError, OverflowError):
        return False
    return call[0] == 0xE8 and SITE + 5 + struct.unpack('<i', call[1:])[0] in TARGETS and base <= slot < base + CODE_END


def find_base(p):
    if is_game(p, NATIVE_BASE):
        return NATIVE_BASE
    return next((r.start for r in p.regions() if is_game(p, r.start)), None)


def attach(client=None):
    """(Proc, base) of the running game. Raises GuestError with words for whoever reads it."""
    found = [client] if client else clients()
    if not found:
        raise GuestError('the game is not running')
    why, got = None, []
    for c in found:
        try:
            p = Proc(c.pid)
        except GuestError as exc:
            why = exc
            continue
        base = find_base(p)
        if base is not None:
            got.append((p, base))
    if len(got) > 1:
        raise GuestError(f'the game runs {len(got)} times: close all but one')
    if got:
        return got[0]
    raise why or GuestError('the game program (build 56578) is not in memory yet, or this is another build')


class _Proc:
    def u(self, addr, fmt):
        return struct.unpack('<' + fmt, self.read(addr, struct.calcsize('<' + fmt)))[0]

    def some(self, addr, n):
        """Up to n bytes: what can be read of them, maybe none."""
        try:
            return self.read(addr, n)
        except OSError:
            return b''


# -- Windows -------------------------------------------------------------------------------------------------------------------------------------
def _k32():
    from ctypes import wintypes as wt
    k = ctypes.WinDLL('kernel32', use_last_error=True)
    size, ptr = ctypes.c_size_t, ctypes.c_void_p
    k.OpenProcess.restype, k.OpenProcess.argtypes = wt.HANDLE, [wt.DWORD, wt.BOOL, wt.DWORD]
    k.CloseHandle.argtypes = [wt.HANDLE]
    k.K32EnumProcesses.argtypes = [ptr, wt.DWORD, ptr]
    k.QueryFullProcessImageNameW.argtypes = [wt.HANDLE, wt.DWORD, ptr, ptr]
    k.GetProcessTimes.argtypes = [wt.HANDLE, ptr, ptr, ptr, ptr]
    k.GetProcessIoCounters.argtypes = [wt.HANDLE, ptr]
    k.GetExitCodeProcess.argtypes = [wt.HANDLE, ptr]
    k.ReadProcessMemory.argtypes = k.WriteProcessMemory.argtypes = [wt.HANDLE, ptr, ptr, size, ptr]
    k.VirtualAllocEx.restype, k.VirtualAllocEx.argtypes = ptr, [wt.HANDLE, ptr, size, wt.DWORD, wt.DWORD]
    k.VirtualQueryEx.restype, k.VirtualQueryEx.argtypes = size, [wt.HANDLE, ptr, ptr, size]
    k.VirtualProtectEx.argtypes = [wt.HANDLE, ptr, size, wt.DWORD, ptr]
    k.FlushInstructionCache.argtypes = [wt.HANDLE, ptr, size]
    return k


class _MBI(ctypes.Structure):
    _fields_ = [('BaseAddress', ctypes.c_uint64), ('AllocationBase', ctypes.c_uint64), ('AllocationProtect', ctypes.c_uint32),
                ('PartitionId', ctypes.c_uint16), ('RegionSize', ctypes.c_uint64), ('State', ctypes.c_uint32), ('Protect', ctypes.c_uint32),
                ('Type', ctypes.c_uint32)]


class WinProc(_Proc):
    def __init__(self, pid):
        self.pid, self.k, self.nt = pid, _k32(), ctypes.WinDLL('ntdll')
        self.nt.NtSuspendProcess.argtypes = self.nt.NtResumeProcess.argtypes = [ctypes.c_void_p]
        self.h = self.k.OpenProcess(0x0010 | 0x0020 | 0x0008 | 0x0400 | 0x0800, False, pid)
        if not self.h:
            raise GuestError(f'Windows does not let us look into the game (error {ctypes.get_last_error()}): start both as the same user')

    def some(self, addr, n):
        buf, got = ctypes.create_string_buffer(n), ctypes.c_size_t()
        ok = self.k.ReadProcessMemory(self.h, addr, buf, n, ctypes.byref(got))
        return buf.raw[:got.value] if ok else b''

    def read(self, addr, n):
        out = self.some(addr, n)
        if len(out) != n:
            raise OSError(f'read {addr:#x}+{n:#x} failed ({ctypes.get_last_error()})')
        return out

    def write(self, addr, data):
        got = ctypes.c_size_t()
        if not self.k.WriteProcessMemory(self.h, addr, bytes(data), len(data), ctypes.byref(got)) or got.value != len(data):
            raise OSError(f'write {addr:#x} failed ({ctypes.get_last_error()})')

    def alloc(self, n, code=False):
        at = self.k.VirtualAllocEx(self.h, None, n, 0x3000, 0x40 if code else 0x04)
        if not at:
            raise OSError(f'VirtualAllocEx failed ({ctypes.get_last_error()})')
        return at

    def regions(self, lo=0, hi=0x7FFFFFFF0000, writable=False):
        m, at = _MBI(), lo
        while at < hi and self.k.VirtualQueryEx(self.h, at, ctypes.byref(m), ctypes.sizeof(m)):
            can = bool(m.Protect & 0xCC)
            if m.State == 0x1000 and m.Protect & 0xEE and not m.Protect & 0x100 and (can or not writable):
                yield Region(m.BaseAddress, m.RegionSize, can)
            at = m.BaseAddress + m.RegionSize

    @contextlib.contextmanager
    def frozen(self):
        if self.nt.NtSuspendProcess(self.h) != 0:
            raise OSError('NtSuspendProcess failed')
        try:
            yield
        finally:
            self.nt.NtResumeProcess(self.h)

    def patch(self, addr, data):
        with self.frozen():                                         # half a jump in a function that runs every frame ends the game
            old, was = ctypes.c_uint32(), ctypes.c_uint32()
            if not self.k.VirtualProtectEx(self.h, addr, len(data), 0x40, ctypes.byref(old)):
                raise OSError(f'VirtualProtectEx {addr:#x} failed ({ctypes.get_last_error()})')
            self.write(addr, data)
            self.k.VirtualProtectEx(self.h, addr, len(data), old.value, ctypes.byref(was))
            self.k.FlushInstructionCache(self.h, addr, len(data))

    def alive(self):
        code = ctypes.c_uint32()
        return not self.k.GetExitCodeProcess(self.h, ctypes.byref(code)) or code.value == 259


# -- Linux ---------------------------------------------------------------------------------------------------------------------------------------
class _Regs(ctypes.Structure):                                      # struct user_regs_struct, x86-64
    _fields_ = [(n, ctypes.c_uint64) for n in ('r15 r14 r13 r12 rbp rbx r11 r10 r9 r8 rax rcx rdx rsi rdi orig_rax rip cs eflags rsp ss '
                                               'fs_base gs_base ds es fs gs').split()]


SINGLESTEP, GETREGS, SETREGS, DETACH, SEIZE, INTERRUPT = 9, 12, 13, 17, 0x4206, 0x4207
WALL, EVENT_STOP = 0x40000000, 128
SYS_MMAP, SYS_MPROTECT = 9, 10
SCOPE = '/proc/sys/kernel/yama/ptrace_scope'


def _scope():
    try:
        with open(SCOPE, encoding='ascii') as f:
            return int(f.read())
    except (OSError, ValueError):
        return 0


class LinuxProc(_Proc):
    ROOM = 1 << 20                                                  # new memory is asked for in pieces of this size: every one stops the game for a moment

    def __init__(self, pid):
        self.pid = self.h = pid
        self.start = started(pid)
        self.libc = ctypes.CDLL(None, use_errno=True)
        self.libc.ptrace.restype = ctypes.c_long
        self.libc.ptrace.argtypes = [ctypes.c_long, ctypes.c_long, ctypes.c_void_p, ctypes.c_void_p]
        self.stopped, self.free, self.gate = None, {}, None
        try:
            self.fd = os.open(f'/proc/{pid}/mem', os.O_RDWR | os.O_CLOEXEC)
        except PermissionError:
            raise GuestError(self._denied()) from None
        except OSError as exc:
            raise GuestError(f'the game is gone ({exc.strerror})') from None

    def __del__(self):
        if getattr(self, 'fd', None) is not None:
            os.close(self.fd)

    @staticmethod
    def _denied():
        if _scope() in (1, 2):
            return ('Linux does not let the bots look into the game. This allows it until the next restart of the PC:\n'
                    '    sudo sysctl kernel.yama.ptrace_scope=0')
        if _scope() == 3:
            return 'Linux does not let any program look into another one here (kernel.yama.ptrace_scope = 3, until the next restart)'
        return 'Linux does not let the bots look into the game: start both as the same user'

    def some(self, addr, n):
        try:
            return os.pread(self.fd, n, addr)
        except (OSError, OverflowError):
            return b''

    def read(self, addr, n):
        out = self.some(addr, n)
        while 0 < len(out) < n:                                     # (one read ends at 2 GB, and where the memory ends)
            more = self.some(addr + len(out), n - len(out))
            if not more:
                break
            out += more
        if len(out) != n:
            raise OSError(f'read {addr:#x}+{n:#x} failed')
        return out

    def write(self, addr, data):
        data = bytes(data)
        try:
            done = os.pwrite(self.fd, data, addr) if data else 0
        except (OSError, OverflowError) as exc:
            raise OSError(f'write {addr:#x} failed ({exc})') from None
        if done != len(data):
            raise OSError(f'write {addr:#x} failed: {done} of {len(data)} bytes')

    def _maps(self):
        try:
            with open(f'/proc/{self.pid}/maps', encoding='utf-8', errors='replace') as f:
                for line in f:
                    a = line.split(None, 5)
                    lo, hi = (int(v, 16) for v in a[0].split('-'))
                    yield lo, hi, a[1], a[5].strip() if len(a) > 5 else ''
        except OSError:
            return

    def regions(self, lo=0, hi=0x7FFFFFFF0000, writable=False):
        for a, b, how, name in list(self._maps()):
            if b > lo and a < hi and how[0] == 'r' and (how[1] == 'w' or not writable) and not name.startswith(('/dev/', '[v')):
                yield Region(a, b - a, how[1] == 'w')

    # (every ptrace call has to come from the thread that made the first one: all of it happens inside one `with`)
    def _pt(self, what, tid, addr=0, data=0):
        ctypes.set_errno(0)
        if self.libc.ptrace(what, tid, addr, data) == -1 and ctypes.get_errno():
            raise OSError(ctypes.get_errno(), f'ptrace {what:#x}: {os.strerror(ctypes.get_errno())}')

    def _wait(self, tid, secs=5.0):
        """The state it stopped in, or None when the thread is over."""
        end_ = time.monotonic() + secs
        while True:
            try:
                got, status = os.waitpid(tid, WALL | os.WNOHANG)
            except ChildProcessError:
                return None
            if got:
                return status if os.WIFSTOPPED(status) else None
            if time.monotonic() > end_:
                raise OSError(f'thread {tid} of the game does not stop')
            time.sleep(0.0002)

    @contextlib.contextmanager
    def frozen(self):
        """Every thread of the game stands still in here. A signal that was on its way to one is handed to it when it goes on."""
        if self.stopped is not None:
            yield
            return
        self.stopped = held = {}
        try:
            while True:                                             # until no thread is left that we have not seen: they start new ones meanwhile
                new = [t for t in map(int, os.listdir(f'/proc/{self.pid}/task')) if t not in held]
                if not new:
                    break
                mine = []
                for tid in new:
                    try:
                        self._pt(SEIZE, tid)
                    except ProcessLookupError:
                        held[tid] = None
                        continue
                    except PermissionError:
                        raise GuestError(self._denied()) from None
                    held[tid] = 0
                    self._pt(INTERRUPT, tid)
                    mine.append(tid)
                for tid in mine:
                    status = self._wait(tid)
                    if status is None:
                        held[tid] = None
                    elif status >> 16 != EVENT_STOP:
                        held[tid] = os.WSTOPSIG(status)
            yield
        finally:
            self.stopped = None
            for tid, sig in held.items():
                if sig is not None:
                    with contextlib.suppress(OSError):
                        self._pt(DETACH, tid, 0, sig)

    def _regs(self, tid):
        r = _Regs()
        self._pt(GETREGS, tid, 0, ctypes.addressof(r))
        return r

    def _syscall_at(self):
        """Where the process has a `syscall` instruction of its own: in the kernel's page (vdso), else in its C library."""
        for want in ('[vdso]', 'libc', 'ld-'):
            for a, b, how, name in list(self._maps()):
                if 'x' in how and (name == want or want in os.path.basename(name)):
                    i = self.some(a, b - a).find(b'\x0f\x05')
                    if i >= 0:
                        return a + i
        raise OSError('no way into the kernel found in the game\'s process')

    def _syscall(self, nr, *args):
        """One system call made by the game's process: a stopped thread runs a single `syscall` instruction and is put back as it was."""
        self.gate = self.gate or self._syscall_at()
        with self.frozen():
            tid = next((t for t, sig in self.stopped.items() if sig == 0), None)       # not one that is about to take a signal
            if tid is None:
                raise OSError('no thread of the game is free for a moment')
            was = self._regs(tid)
            r = _Regs.from_buffer_copy(was)
            r.rax, r.orig_rax, r.rip = nr, 2 ** 64 - 1, self.gate
            r.rdi, r.rsi, r.rdx, r.r10, r.r8, r.r9 = (v % 2 ** 64 for v in (*args, 0, 0, 0, 0, 0, 0)[:6])
            self._pt(SETREGS, tid, 0, ctypes.addressof(r))
            try:
                for _ in range(50):
                    self._pt(SINGLESTEP, tid)
                    status = self._wait(tid)
                    if status is None:
                        self.stopped[tid] = None
                        raise OSError('the game was closed')
                    now = self._regs(tid)
                    if now.rip == self.gate + 2:
                        break
                    if os.WSTOPSIG(status) != signal.SIGTRAP:       # a signal came first: it gets it when it goes on
                        self.stopped[tid] = os.WSTOPSIG(status)
                else:
                    raise OSError('the game\'s thread did not make the call')
            finally:
                if self.stopped[tid] is not None:
                    self._pt(SETREGS, tid, 0, ctypes.addressof(was))
        if now.rax >= 2 ** 64 - 4095:
            err = 2 ** 64 - now.rax
            raise OSError(err, f'the game\'s process: {os.strerror(err)}')
        return now.rax

    def alloc(self, n, code=False):
        n = (n + 0xFFF) & ~0xFFF
        at, left = self.free.get(code, (0, 0))
        if left < n:
            left = max(n, self.ROOM)
            at = self._syscall(SYS_MMAP, 0, left, 7 if code else 3, 0x22, -1, 0)       # private, anonymous
        self.free[code] = (at + n, left - n)
        return at

    def patch(self, addr, data):
        data = bytes(data)
        for _ in range(100):
            with self.frozen():
                # a thread that stands in the middle of these bytes would go on in the middle of the new ones: let it get out first
                inside = any(addr < self._regs(t).rip < addr + len(data) for t, sig in self.stopped.items() if sig is not None)
                if not inside:
                    try:
                        self.write(addr, data)                      # the kernel lets this through to private read-only pages, but not to shared ones
                    except OSError:
                        lo, hi = addr & ~0xFFF, (addr + len(data) + 0xFFF) & ~0xFFF
                        self._syscall(SYS_MPROTECT, lo, hi - lo, 7)
                        self.write(addr, data)
                    return
            time.sleep(0.001)
        raise OSError(f'{addr:#x}: a thread of the game never leaves this place')

    def alive(self):
        try:
            with open(f'/proc/{self.pid}/stat', encoding='utf-8', errors='replace') as f:
                return f.read().rpartition(')')[2].split()[0] not in 'ZX' and started(self.pid) == self.start
        except (OSError, IndexError):
            return False


# -- macOS ---------------------------------------------------------------------------------------------------------------------------------------
class _Basic64(ctypes.Structure):                                   # vm_region_basic_info_data_64_t
    _pack_ = 4
    _fields_ = [('protection', ctypes.c_int), ('max_protection', ctypes.c_int), ('inheritance', ctypes.c_uint), ('shared', ctypes.c_uint),
                ('reserved', ctypes.c_uint), ('offset', ctypes.c_uint64), ('behavior', ctypes.c_int), ('wired', ctypes.c_ushort)]


class MacProc(_Proc):
    """The emulator under Rosetta, through the kernel's Mach calls. Never run against the game: whether Rosetta notices code that is changed from outside, and
    whether the emulator may be opened at all, is not known."""

    def __init__(self, pid):
        self.pid, self.s = pid, ctypes.CDLL('/usr/lib/libSystem.B.dylib')
        s, task, addr = self.s, ctypes.c_uint32, ctypes.c_uint64
        s.mach_task_self.restype = task
        s.task_for_pid.argtypes = [task, ctypes.c_int, ctypes.c_void_p]
        s.task_suspend.argtypes = s.task_resume.argtypes = [task]
        s.mach_vm_read_overwrite.argtypes = [task, addr, addr, ctypes.c_void_p, ctypes.c_void_p]
        s.mach_vm_write.argtypes = [task, addr, ctypes.c_char_p, ctypes.c_uint32]
        s.mach_vm_allocate.argtypes = [task, ctypes.c_void_p, addr, ctypes.c_int]
        s.mach_vm_protect.argtypes = [task, addr, addr, ctypes.c_int, ctypes.c_int]
        s.mach_vm_region.argtypes = [task, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
        t = task()
        if s.task_for_pid(s.mach_task_self(), pid, ctypes.byref(t)):
            raise GuestError('macOS does not let the bots look into the emulator. Start them with sudo; if that does not help, this build of the emulator '
                             'does not allow it')
        self.h = t.value

    def _ok(self, kr, what):
        if kr:
            raise OSError(f'{what} failed (Mach error {kr})')

    def read(self, addr, n):
        buf, got = ctypes.create_string_buffer(n), ctypes.c_uint64()
        self._ok(self.s.mach_vm_read_overwrite(self.h, addr, n, buf, ctypes.byref(got)) or got.value != n, f'read {addr:#x}+{n:#x}')
        return buf.raw

    def write(self, addr, data):
        self._ok(self.s.mach_vm_write(self.h, addr, bytes(data), len(data)), f'write {addr:#x}')

    def alloc(self, n, code=False):
        at = ctypes.c_uint64()
        self._ok(self.s.mach_vm_allocate(self.h, ctypes.byref(at), n, 1), 'mach_vm_allocate')
        self._ok(self.s.mach_vm_protect(self.h, at, n, 0, 7 if code else 3), 'mach_vm_protect')
        return at.value

    def _region(self, addr):
        at, size, info, count, name = ctypes.c_uint64(addr), ctypes.c_uint64(), _Basic64(), ctypes.c_uint32(9), ctypes.c_uint32()
        if self.s.mach_vm_region(self.h, ctypes.byref(at), ctypes.byref(size), 9, ctypes.byref(info), ctypes.byref(count), ctypes.byref(name)):
            return None
        return at.value, size.value, info.protection

    def regions(self, lo=0, hi=0x7FFFFFFF0000, writable=False):
        got = self._region(lo)
        while got and got[0] < hi:
            if got[2] & 1 and (got[2] & 2 or not writable):
                yield Region(got[0], got[1], bool(got[2] & 2))
            got = self._region(got[0] + got[1])

    @contextlib.contextmanager
    def frozen(self):
        self._ok(self.s.task_suspend(self.h), 'task_suspend')
        try:
            yield
        finally:
            self.s.task_resume(self.h)

    def patch(self, addr, data):
        with self.frozen():
            was = (self._region(addr) or (0, 0, 5))[2]
            self._ok(self.s.mach_vm_protect(self.h, addr, len(data), 0, 3 | 0x10), 'mach_vm_protect')      # 0x10: a copy of our own
            self.write(addr, data)
            self._ok(self.s.mach_vm_protect(self.h, addr, len(data), 0, was), 'mach_vm_protect')

    def alive(self):
        try:
            os.kill(self.pid, 0)
        except ProcessLookupError:
            return False
        except OSError:
            pass
        return True


Proc = WinProc if WINDOWS else MacProc if MAC else LinuxProc
