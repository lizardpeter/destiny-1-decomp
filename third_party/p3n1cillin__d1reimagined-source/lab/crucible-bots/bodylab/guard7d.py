# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: every eboot address, offset and code site in this file is for build 56578 (the 01.33 eboot).
# Source: unverified. Read from the client's code in live lab sessions (emulator a5784ec); no Ghidra export or
# capture backs them yet. Re-derive before trusting them (see README.md).
"""py job (01:30): guard the 0x7D6737 crash (eboot 56578 offsets; STATUS 13 Dec 00:49).
0x7D66A0(handle, f0, f1) resolves an object by handle index only and walks its list (+0x2B8 count, +0x2C0 a
self-relative pointer). With a body destroyed that tick the object is stale and the walk reads garbage. The guard,
at 0x7D6708 (`mov r12,[r13+0x2B8]; test r12d,r12d; jle`), returns 0 (as the empty-list path does) when the count is
over 256 or the list offset is 1 GB or more away from the object; it counts every refusal.
    guard7d.py install | status | remove"""
import os, sys, struct, ctypes, json
from ctypes import wintypes as wt
HERE = os.path.dirname(os.path.abspath(__file__)); MOD = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(MOD, 'lab'))
import lab
SITE, CONT, BAIL, TRAMP = 0x7D6708, 0x7D6714, 0x7D675D, 0x18D43C0  # 56578 eboot address, unverified
ORIG = bytes.fromhex('4d8ba5b80200004585e47e49')
CAVE = bytes.fromhex('4d8ba5b80200004585e47e294181fc00010000771a498b85c0020000488d880000004048c1e91f7506ff250c000000'
                     'ff0516000000ff25080000001111111111111111222222222222222200000000')
CNT = 75
STATE = os.path.join(HERE, 'guard7d.json')


def _state():
    return json.load(open(STATE)) if os.path.exists(STATE) else {}


def install(g, say=print):
    """Install the guard on the open game (brain.run_team calls this). Returns the refusal counter's address."""
    p, base = g.p, g.base
    cur, st = p.read(base + SITE, len(ORIG)), _state()
    if cur != ORIG:
        if cur[0] == 0xE9 and st.get('base') == base:
            say(f'guard 0x7D6737: already on (refusals {struct.unpack("<I", p.read(st["cave"] + CNT, 4))[0]})')
            return st['cave'] + CNT
        say(f'guard 0x7D6737: not installed, 0x7D6708 is not the expected code ({cur.hex()})')
        return None
    pad = p.read(base + TRAMP, 14)
    if any(pad):
        say(f'guard 0x7D6737: not installed, padding 0x18D43C0 is not free ({pad.hex()})')
        return None
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    k32.VirtualAllocEx.restype = ctypes.c_void_p
    k32.VirtualAllocEx.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_size_t, wt.DWORD, wt.DWORD]
    cave = k32.VirtualAllocEx(p.h, None, 0x1000, 0x3000, 0x40)
    if not cave:
        say('guard 0x7D6737: VirtualAllocEx failed'); return None
    c = bytearray(CAVE)
    i = c.index(b'\x11' * 8); c[i:i + 8] = struct.pack('<Q', base + CONT)
    i = c.index(b'\x22' * 8); c[i:i + 8] = struct.pack('<Q', base + BAIL)
    p.write(cave, bytes(c))
    g.g['patch_code'](p, base + TRAMP, b'\xff\x25\x00\x00\x00\x00' + struct.pack('<Q', cave))
    g.g['patch_code'](p, base + SITE, b'\xe9' + struct.pack('<i', base + TRAMP - (base + SITE + 5)) + b'\x90' * 7)
    json.dump({'base': base, 'cave': cave}, open(STATE, 'w'))
    say(f'guard 0x7D6737: on (site {base + SITE:#x} -> cave {cave:#x})')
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
