# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: every eboot address, offset and code site in this file is for build 56578 (the 01.33 eboot).
# Source: unverified. Read from the client's code in live lab sessions (emulator a5784ec); no Ghidra export or
# capture backs them yet. Re-derive before trusting them (see README.md).
"""py job (14 Dec 06:05): guard the 0x13D203 crash (eboot 56578 offsets). 0x13D190 is a small getter (an object and an
index: entry i of obj+0xA60, its handle resolved, then a 16-byte vector from that object's +0x58 table at the entry's
+0x60 index). With a stale entry the address came out as -1 (crash 05:53, read 0xFFFFFFFFFFFFFFFF, PvE hold, both bots
with supers out). The read at 0x13D203 now checks the address is a plausible user pointer; if not the getter returns a
zero vector and counts it. The getter is a leaf (vmovaps; ret), so the cave returns for it.
    guard13d.py install | status | remove"""
import os, sys, struct, ctypes, json
from ctypes import wintypes as wt
HERE = os.path.dirname(os.path.abspath(__file__)); MOD = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(MOD, 'lab'))
import lab
SITE, TRAMP = 0x13D203, 0x18D46C0  # 56578 eboot address, unverified
ORIG = bytes.fromhex('c4c17828440010c3')
CAVE = bytes.fromhex('498d4c00104881f900000100721448baffffffffff7f00004839d17705c5f82801c3ff0508000000'
                     'c5f857c0c30000000000000000')
CNT = 48
STATE = os.path.join(HERE, 'guard13d.json')


def _state():
    return json.load(open(STATE)) if os.path.exists(STATE) else {}


def install(g, say=print):
    """Install the guard on the open game (brain.run_team calls this). Returns the refusal counter's address."""
    p, base = g.p, g.base
    cur, st = p.read(base + SITE, len(ORIG)), _state()
    if cur != ORIG:
        if cur[0] == 0xE9 and st.get('base') == base:
            say(f'guard 0x13D203: already on (refusals {struct.unpack("<I", p.read(st["cave"] + CNT, 4))[0]})')
            return st['cave'] + CNT
        say(f'guard 0x13D203: not installed, 0x13D203 is not the expected code ({cur.hex()})')
        return None
    pad = p.read(base + TRAMP, 14)
    if any(pad):
        say(f'guard 0x13D203: not installed, padding 0x18D46C0 is not free ({pad.hex()})')
        return None
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    k32.VirtualAllocEx.restype = ctypes.c_void_p
    k32.VirtualAllocEx.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_size_t, wt.DWORD, wt.DWORD]
    cave = k32.VirtualAllocEx(p.h, None, 0x1000, 0x3000, 0x40)
    if not cave:
        say('guard 0x13D203: VirtualAllocEx failed'); return None
    p.write(cave, CAVE)
    g.g['patch_code'](p, base + TRAMP, b'\xff\x25\x00\x00\x00\x00' + struct.pack('<Q', cave))
    g.g['patch_code'](p, base + SITE, b'\xe9' + struct.pack('<i', base + TRAMP - (base + SITE + 5)) + b'\x90' * 3)
    json.dump({'base': base, 'cave': cave}, open(STATE, 'w'))
    say(f'guard 0x13D203: on (site {base + SITE:#x} -> cave {cave:#x})')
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
