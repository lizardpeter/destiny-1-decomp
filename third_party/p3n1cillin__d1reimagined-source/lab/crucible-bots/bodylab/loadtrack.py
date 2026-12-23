# SPDX-License-Identifier: GPL-2.0-or-later
"""Load times: time every load state and show what the PC is doing during it. Read-only.
Follows the emulator log and stamps each "Entering state '...'" line as it appears (the log has no clock), and once a
second records the emulator's CPU time and disk reads (Win32 GetProcessTimes / GetProcessIoCounters on shadPS4) and
the fork's 'D1 threads' report. At the end: seconds spent in each state, and for each state the CPU (cores busy),
disk read MB/s, package opens and the busiest emulator threads. Run it BEFORE launching a load:
    loadtrack.py [secs=600] [tag=WORD] [until=activity:in_world]
Writes loadtrack.txt (summary) and loadtrack-<time>.json (per-second series)."""
import ctypes, ctypes.wintypes as wt, json, os, re, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); MOD = os.path.dirname(HERE)
APP = os.path.normpath(os.path.join(MOD, json.load(open(os.path.join(MOD, 'mod.json')))['d1reimagined_app']))
SHADLOG = os.environ.get('D1_SHAD_LOG') or os.path.join(APP, 'bin', 'shadPS4', 'user', 'log', 'shad_log.txt')   # the emulator log
O = dict(a.split('=', 1) for a in sys.argv[1:] if '=' in a)
SECS, TAG, UNTIL = float(O.get('secs', 600)), O.get('tag', ''), O.get('until', 'activity:in_world')
OUT = open(os.path.join(HERE, 'loadtrack.txt'), 'a')
def say(m):
    line = f'{time.strftime("%H:%M:%S")} {m}'; print(line, flush=True); OUT.write(line + '\n'); OUT.flush()
k32 = ctypes.WinDLL('kernel32', use_last_error=True)
class IO(ctypes.Structure):
    _fields_ = [(n, ctypes.c_ulonglong) for n in ('ReadOps', 'WriteOps', 'OtherOps', 'ReadBytes', 'WriteBytes', 'OtherBytes')]
def emu_pid():
    r = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq shadPS4.exe', '/FO', 'CSV', '/NH'], capture_output=True, text=True)
    m = re.search(r'"shadPS4\.exe","(\d+)"', r.stdout)
    return int(m.group(1)) if m else None
def sample(h):
    io = IO(); c, e, k, u = wt.FILETIME(), wt.FILETIME(), wt.FILETIME(), wt.FILETIME()
    if not k32.GetProcessIoCounters(h, ctypes.byref(io)) or not k32.GetProcessTimes(h, ctypes.byref(c), ctypes.byref(e), ctypes.byref(k), ctypes.byref(u)):
        return None
    ft = lambda f: ((f.dwHighDateTime << 32) | f.dwLowDateTime) / 1e7
    return io.ReadBytes, ft(k) + ft(u)
pos = os.path.getsize(SHADLOG) if os.path.exists(SHADLOG) else 0
head0 = None
t0 = time.time(); states = [(0.0, 'start')]; series = []; h = None; pid = None; last = None
say(f'loadtrack {TAG}: watching for up to {SECS:.0f} s, until {UNTIL}')
while time.time() - t0 < SECS:
    now = time.time() - t0
    if h is not None:
        code = wt.DWORD()
        if not k32.GetExitCodeProcess(h, ctypes.byref(code)) or code.value != 259:   # 259 = STILL_ACTIVE
            say(f'emulator {pid} exited at +{now:.1f} s'); k32.CloseHandle(h); h = None; last = None
    if h is None:
        pid = emu_pid()
        if pid:
            h = k32.OpenProcess(0x1000 | 0x0400, False, pid)   # QUERY_LIMITED_INFORMATION | QUERY_INFORMATION
            say(f'emulator pid {pid} at +{now:.1f} s')
    try:
        n = os.path.getsize(SHADLOG)
        with open(SHADLOG, 'rb') as f:
            head = f.read(256)
        if n < pos or (head0 is not None and head != head0):
            say(f'emulator log restarted at +{now:.1f} s'); pos = 0
        head0 = head
        with open(SHADLOG, 'rb') as f:
            f.seek(pos); d = f.read(n - pos); pos = n
    except OSError:
        d = b''
    rec = {'t': round(now, 1), 'state': states[-1][1], 'pkg': 0}
    for l in d.replace(b'\0', b'').decode('utf-8', 'replace').splitlines():
        m = re.search(r"Entering state '([^']+)'", l)
        if m:
            states.append((round(now, 1), m.group(1)))
        if 'package' in l.lower() and ('open' in l.lower() or 'load' in l.lower()):
            rec['pkg'] += 1
        if 'D1 threads' in l:
            rec['threads'] = re.findall(r'([A-Za-z:#/ 0-9]+?)/\d+ (\d+)%', l)[:5]
    s = sample(h) if h else None
    if s and last:
        rec['read_mbs'] = round((s[0] - last[0]) / 1e6, 1); rec['cores'] = round(s[1] - last[1], 2)
    last = s or last
    series.append(rec)
    if states[-1][1] == UNTIL and now - states[-1][0] > 5:
        break
    time.sleep(1.0)
states.append((round(time.time() - t0, 1), 'end'))
say(f'loadtrack {TAG}: ' + ' -> '.join(f'{s} @{t}s' for t, s in states))
for (t, s), (t2, _) in zip(states, states[1:]):
    seg = [r for r in series if t <= r['t'] < t2]
    if not seg or t2 - t < 2:
        continue
    rd = [r.get('read_mbs', 0) for r in seg]; cpu = [r.get('cores', 0) for r in seg]
    c = sum(cpu) / len(seg); mb = sum(rd) / len(seg)
    why = 'disk' if mb > 150 else ('one busy thread' if 0.8 <= c < 1.6 else ('CPU' if c >= 1.6 else 'WAITING (little disk or CPU: network / server / timer)'))
    say(f'  {s}: {t2 - t:.0f} s, disk read {sum(rd):.0f} MB ({max(rd):.0f} MB/s peak), CPU {c:.2f} cores avg, package lines {sum(r["pkg"] for r in seg)} -> {why}')
json.dump({'tag': TAG, 'states': states, 'series': series}, open(os.path.join(HERE, f'loadtrack-{time.strftime("%Y%m%d-%H%M%S")}.json'), 'w'))
