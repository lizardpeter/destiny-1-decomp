# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: every eboot address, offset and code site in this file is for build 56578 (the 01.33 eboot).
# Source: unverified. Read from the client's code in live lab sessions (emulator a5784ec); no Ghidra export or
# capture backs them yet. Re-derive before trusting them (see README.md).
"""py job (14 Dec 00:35): guard the 0x82BEB7 crash (eboot 56578 offsets; 23:53 and 00:28, same fault address
0x22DC5C988 both times). 0xC2BE10 walks the entries of a replicated update and resolves each entry's handle; a garbage
handle indexes past its pool (index x stride 0xBB800 on a pool smaller than that). The guard skips an entry whose
index x stride is 0xB8000 or more (the loop's next entry, 0x82BEDE) and counts it; others resolve as written.
    guard82b.py install | status | remove"""
import os, sys, struct, ctypes, json
from ctypes import wintypes as wt
HERE = os.path.dirname(os.path.abspath(__file__)); MOD = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(MOD, 'lab'))
import lab
SITE, CONT, BAIL, TRAMP = 0x82BEB7, 0x82BEC2, 0x82BEDE, 0x18D4640  # 56578 eboot address, unverified
ORIG = bytes.fromhex('48235407084801c74829d7')
# 14 Dec 17:55: the cave also bails when the table pointer (rdi) is null or tiny: run 17:48 crashed INSIDE this cave
# replaying 'and rdx,[rdi+rax+8]' with rdi = 0 (read at 0x8)
CAVE = bytes.fromhex('4881ff000001007219483d00800b00731148235407084801c74829d7ff250c000000ff0516000000ff250800'
                     '00001111111111111111222222222222222200000000')
CNT = 62
STATE = os.path.join(HERE, 'guard82b.json')


def _state():
    return json.load(open(STATE)) if os.path.exists(STATE) else {}


def install(g, say=print):
    """Install the guard on the open game (brain.run_team calls this). Returns the refusal counter's address."""
    p, base = g.p, g.base
    cur, st = p.read(base + SITE, len(ORIG)), _state()
    if cur != ORIG:
        if cur[0] == 0xE9 and st.get('base') == base:
            say(f'guard 0x82BEB7: already on (refusals {struct.unpack("<I", p.read(st["cave"] + CNT, 4))[0]})')
            return st['cave'] + CNT
        say(f'guard 0x82BEB7: not installed, 0x82BEB7 is not the expected code ({cur.hex()})')
        return None
    pad = p.read(base + TRAMP, 14)
    if any(pad):
        say(f'guard 0x82BEB7: not installed, padding 0x18D4640 is not free ({pad.hex()})')
        return None
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    k32.VirtualAllocEx.restype = ctypes.c_void_p
    k32.VirtualAllocEx.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_size_t, wt.DWORD, wt.DWORD]
    cave = k32.VirtualAllocEx(p.h, None, 0x1000, 0x3000, 0x40)
    if not cave:
        say('guard 0x82BEB7: VirtualAllocEx failed'); return None
    c = bytearray(CAVE)
    i = c.index(b'\x11' * 8); c[i:i + 8] = struct.pack('<Q', base + CONT)
    i = c.index(b'\x22' * 8); c[i:i + 8] = struct.pack('<Q', base + BAIL)
    p.write(cave, bytes(c))
    g.g['patch_code'](p, base + TRAMP, b'\xff\x25\x00\x00\x00\x00' + struct.pack('<Q', cave))
    g.g['patch_code'](p, base + SITE, b'\xe9' + struct.pack('<i', base + TRAMP - (base + SITE + 5)) + b'\x90' * 6)
    json.dump({'base': base, 'cave': cave}, open(STATE, 'w'))
    say(f'guard 0x82BEB7: on (site {base + SITE:#x} -> cave {cave:#x})')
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
