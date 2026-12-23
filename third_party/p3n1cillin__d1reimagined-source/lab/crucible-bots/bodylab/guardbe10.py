# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: every eboot address, offset and code site in this file is for build 56578 (the 01.33 eboot).
# Source: unverified. Read from the client's code in live lab sessions (emulator a5784ec); no Ghidra export or
# capture backs them yet. Re-derive before trusting them (see README.md).
"""py job (09:40): guard the 0x82BE57 crash, the same corrupt update one call later (guard829.py's sibling).
0x82BDBA calls 0xC2BE10 (e+0x82BE10) with the update at r12: it walks count [r12] entries through the self-relative
pointer [r12+8]. At 09:25:42 (two bots killed each other in the same tick) that pointer was garbage and the walk
faulted at e+0x82BE57. The guard skips the call (to the function's `mov al,1` return, e+0x82BDC8) when the count
is positive and the offset is 1 GB or more; it counts refusals. guard829's own bail lands on this site.
    guardbe10.py install | status | remove
ORIGINAL DOCSTRING OF guard829.py: guard the 0x8293A0 crash (eboot 56578 offsets; STATUS 13 Dec).
0x829300 walks a command list of a replicated update (count +0x18, self-relative pointers at +0x20 and +0x30 of the
update 0xC2BD10 is given); at 01:00:17, 03:21:57 and 05:08:3x the list pointer was garbage and the walk faulted. The
guard, at its call site 0x82BD99 (`mov rax,[r12+0x40]; xor ecx,ecx`), skips the call when either self-relative
offset is 1 GB or more; it counts refusals.
    guard829.py install | status | remove"""
import os, sys, struct, ctypes, json
from ctypes import wintypes as wt
HERE = os.path.dirname(os.path.abspath(__file__)); MOD = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(MOD, 'lab'))
import lab
SITE, CONT, BAIL, TRAMP = 0x82BDBA, 0x82BDC3, 0x82BDC8, 0x18D4440  # 56578 eboot address, unverified
ORIG = bytes.fromhex('4c89ff4489f64c89e2')
CAVE = bytes.fromhex('49833c24007e12498b442408488d880000004048c1e91f750f4c89ff4489f64c89e2ff250c000000'
                     'ff0516000000ff25080000001111111111111111222222222222222200000000')
CNT = 68
STATE = os.path.join(HERE, 'guardbe10.json')


def _state():
    return json.load(open(STATE)) if os.path.exists(STATE) else {}


def install(g, say=print):
    """Install the guard on the open game (brain.run_team calls this). Returns the refusal counter's address."""
    p, base = g.p, g.base
    cur, st = p.read(base + SITE, len(ORIG)), _state()
    if cur != ORIG:
        if cur[0] == 0xE9 and st.get('base') == base:
            say(f'guard 0x82BE57: already on (refusals {struct.unpack("<I", p.read(st["cave"] + CNT, 4))[0]})')
            return st['cave'] + CNT
        say(f'guard 0x82BE57: not installed, 0x82BDBA is not the expected code ({cur.hex()})')
        return None
    pad = p.read(base + TRAMP, 14)
    if any(pad):
        say(f'guard 0x82BE57: not installed, padding 0x18D4440 is not free ({pad.hex()})')
        return None
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    k32.VirtualAllocEx.restype = ctypes.c_void_p
    k32.VirtualAllocEx.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_size_t, wt.DWORD, wt.DWORD]
    cave = k32.VirtualAllocEx(p.h, None, 0x1000, 0x3000, 0x40)
    if not cave:
        say('guard 0x82BE57: VirtualAllocEx failed'); return None
    c = bytearray(CAVE)
    i = c.index(b'\x11' * 8); c[i:i + 8] = struct.pack('<Q', base + CONT)
    i = c.index(b'\x22' * 8); c[i:i + 8] = struct.pack('<Q', base + BAIL)
    p.write(cave, bytes(c))
    g.g['patch_code'](p, base + TRAMP, b'\xff\x25\x00\x00\x00\x00' + struct.pack('<Q', cave))
    g.g['patch_code'](p, base + SITE, b'\xe9' + struct.pack('<i', base + TRAMP - (base + SITE + 5)) + b'\x90' * 4)
    json.dump({'base': base, 'cave': cave}, open(STATE, 'w'))
    say(f'guard 0x82BE57: on (site {base + SITE:#x} -> cave {cave:#x})')
    return cave + CNT


def refusals(g):
    st = _state()
    if st.get('base') != g.base or g.p.read(g.base + SITE, 1)[0] != 0xE9:
        return None
    return struct.unpack('<I', g.p.read(st['cave'] + CNT, 4))[0]


if __name__ == '__main__':
    g = lab.Game()
    cmd = sys.argv[1] if len(sys.argv) > 1 else 'status'
    if cmd == 'install':
        install(g)
    elif cmd == 'status':
        r = refusals(g)
        print('not installed' if r is None else f'installed; refusals {r}')
    elif cmd == 'remove':
        st = _state()
        if g.p.read(g.base + SITE, 1)[0] == 0xE9 and st.get('base') == g.base:
            g.g['patch_code'](g.p, g.base + SITE, ORIG); print('removed')
