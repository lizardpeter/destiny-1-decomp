# SPDX-License-Identifier: GPL-2.0-or-later
"""py job: find the game's own nav mesh for the loaded map in memory (the decompressed nav tag) and decode it with
d1reimagined's decoder (tools/ps4_setup/d1-navmesh.py decode_tag). Anchor: the link records (0x4C bytes) carry
0x20000000 at +0x3C and +0x44; the layer header's j4 relative pointer points at the first record.
-> navmesh-live.json (layers: verts, polys, links) and navscan.txt"""
import os, sys, struct, json, ctypes, time, re, importlib.util
from ctypes import wintypes as wt
HERE = os.path.dirname(os.path.abspath(__file__)); MOD = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(MOD, 'lab')); sys.path.insert(0, os.path.join(MOD, 'director'))
import lab
g = lab.Game(); p = g.p
LOG = open(os.path.join(HERE, 'navscan.txt'), 'a')
def say(m):
    line = time.strftime('%H:%M:%S ') + m; print(line, flush=True); LOG.write(line + '\n'); LOG.flush()
setup = os.path.dirname(g.g['__file__'])
spec = importlib.util.spec_from_file_location('d1nav', os.path.join(setup, 'd1-navmesh.py'))
nav = importlib.util.module_from_spec(spec); spec.loader.exec_module(nav)
k32 = ctypes.WinDLL('kernel32', use_last_error=True)
class MBI(ctypes.Structure):
    _fields_ = [('BaseAddress', ctypes.c_void_p), ('AllocationBase', ctypes.c_void_p), ('AllocationProtect', wt.DWORD),
                ('PartitionId', wt.WORD), ('RegionSize', ctypes.c_size_t), ('State', wt.DWORD), ('Protect', wt.DWORD),
                ('Type', wt.DWORD)]
k32.VirtualQueryEx.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.POINTER(MBI), ctypes.c_size_t]
k32.VirtualQueryEx.restype = ctypes.c_size_t
k32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
def rd(a, n):
    buf = ctypes.create_string_buffer(n); got = ctypes.c_size_t()
    if k32.ReadProcessMemory(p.h, ctypes.c_void_p(a), buf, n, ctypes.byref(got)) and got.value:
        return buf.raw[:got.value]
    return b''
# a link record from +0x30: u32 1 or 0x201, u32 index, kind byte 1 + 3 bytes, 0x20000000, u32 src, 0x20000000, u32 dst;
# three records in a row (stride 0x4C)
_R = rb'(?:\x01\x00\x00\x00|\x01\x02\x00\x00).{4}\x01.{3}\x00\x00\x00\x20.{4}\x00\x00\x00\x20.{4}'
PAT = re.compile(_R + rb'(?=.{48}' + _R + rb'.{48}' + _R + rb')', re.S)
addr, mbi, t0, starts = 0, MBI(), time.time(), []
scanned = 0
while addr < 0x7FFFFFFFFFFF:
    if not k32.VirtualQueryEx(p.h, ctypes.c_void_p(addr), ctypes.byref(mbi), ctypes.sizeof(mbi)):
        break
    base, size = mbi.BaseAddress or 0, mbi.RegionSize
    if mbi.State == 0x1000 and (mbi.Protect & 0xEE) and not (mbi.Protect & 0x100) and size < (1 << 34):
        off = 0
        while off < size:
            n = min(1 << 24, size - off)
            data = rd(base + off, n); scanned += len(data)
            prev = None
            for m in PAT.finditer(data):
                a = base + off + m.start() - 0x30          # record start
                if prev is None or a - prev != 0x4C:
                    starts.append(a)                         # first record of a run
                prev = a
            off += n
    addr = base + size
say(f'scanned {scanned / 1e9:.2f} GB in {time.time() - t0:.0f} s; {len(starts)} link-array starts')
found = []
for a in starts[:400]:
    lo = max(0, a - 0x800000)
    w = rd(lo, a - lo)
    if len(w) < 0x60:
        continue
    # q at H+0x50 == a - (H + 0x60)
    nq = len(w) // 8
    qs = struct.unpack(f'<{nq}q', w[:nq * 8])
    for i in range(nq - 1, -1, -1):
        H = lo + 8 * i - 0x50
        absolute = qs[i] == a
        if (qs[i] == a - (H + 0x60) and qs[i] > 0) or absolute:
            for k in range(3):
                X = H - 0x20 - 0xD0 * k
                hdr = rd(X, 8)
                if len(hdr) < 8:
                    continue
                total = struct.unpack('<Q', hdr)[0]
                if 0x200 < total < 0x4000000 and X + total >= a:
                    body = bytearray(rd(X, total))
                    if absolute and len(body) == total:
                        # the loader made the pointers absolute: back to relative for the decoder
                        for kk in range(3):
                            h = 0x20 + 0xD0 * kk
                            for j in range(5):
                                at = h + 0x10 + 0x10 * j
                                if at + 8 <= len(body):
                                    v = struct.unpack_from('<q', body, at)[0]
                                    if X <= v < X + total:
                                        struct.pack_into('<q', body, at, v - (X + h + 0x20 + 0x10 * j))
                    body = bytes(body)
                    try:
                        layers = nav.decode_tag(body)
                    except Exception as exc:  # noqa: BLE001
                        layers = []
                    if layers:
                        found.append((X, total, layers))
                        say(f'nav tag at {X:#x} size {total:#x}: {len(layers)} layers; layer 0 {layers[0]["npoly"]} polys, '
                            f'{len(layers[0]["verts"])} verts, origin {[round(v, 1) for v in layers[0]["origin"]]} max {[round(v, 1) for v in layers[0]["max"]]}')
            break
uniq = {}
for X, total, layers in found:
    uniq.setdefault(X, (total, layers))
say(f'{len(uniq)} distinct nav tags decoded')
out = []
for X, (total, layers) in uniq.items():
    out.append({'addr': hex(X), 'size': total, 'layers': [{'origin': L['origin'], 'max': L['max'], 'verts': L['verts'], 'polys': L['polys'],
                'links': [{'src': l['src'], 'dst': l['dst'], 'a': l['a'], 'b': l['b']} for l in L.get('links', [])] if isinstance(L.get('links'), list) else []}
               for L in layers]})
json.dump(out, open(os.path.join(HERE, 'navmesh-live.json'), 'w'))
say('wrote navmesh-live.json')
