"""engine/tag/resource_mip_handles.cpp (000e01e0, 000e00d0, 000e01c0) against the original (native replay,
replay.py).

The tag table (01a238a0) points at probe data; the memory-link walk (000de860) is a recorder that calls back
for up to two resources, and the graphics mip callback (0254ee80) another. Each case hands a random resource and
two random handles (sometimes -1); both sides must make the same calls with the same memory.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "000e01e0", "resource_apply_mip_handles"),
             ("ps4-0133", "000e00d0", "resource_notify_mip_memory_links"), ("ps4-0133", "000e01c0", "resource_invoke_mip_callback")]
CASES = 10000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("resource_mip_handles_probe.cpp", tmp, ["evil/shared/engine/source/engine/tag/resource_mip_handles.cpp"])
        for f in ("probe_hook", "probe_tag_cell", "probe_case"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        lib.recon.argtypes = [C.c_uint32, C.c_uint64, C.c_uint32, C.c_uint32]
        lib.recon_link.argtypes = [C.c_uint64, C.c_void_p]
        with replay.map_image(eboot) as mem:
            struct.pack_into("<Q", mem.view, 0x0254ee80, lib.probe_hook(0))
            mem[0xde860:0xde860 + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(1)) + b"\xff\xe0"
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_tag_cell())
            guard = C.c_uint64(0x5151)  # (000e00d0's stack guard)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            sig = C.CFUNCTYPE(None, C.c_uint64, C.c_uint32, C.c_uint32)
            originals = [sig(mem.addr + 0xe01e0), sig(mem.addr + 0xe00d0)]
            link = C.CFUNCTYPE(None, C.c_uint64, C.c_void_p)(mem.addr + 0xe01c0)
            log = (C.c_uint64 * 256)()
            rng = random.Random(72)
            for i, va in enumerate((0xe01e0, 0xe00d0, 0xe01c0)):
                for case in range(CASES):
                    seed, r = rng.getrandbits(64), rng.getrandbits(64)
                    pair = (C.c_uint64 * 2)(rng.getrandbits(48), rng.getrandbits(48))
                    results = []
                    for side in ("orig", "recon"):
                        hs = lib.probe_case(seed)
                        low, high = hs & 0xFFFFFFFF, hs >> 32
                        if i == 2: (link if side == "orig" else lib.recon_link)(r, pair)
                        elif side == "orig": originals[i](r, low, high)
                        else: lib.recon(i, r, low, high)
                        n = lib.probe_log(log)
                        results.append(list(log[:n]))
                    if results[0] != results[1]:
                        raise AssertionError((hex(va), case, [hex(x) for x in results[0]], [hex(x) for x in results[1]]))
                print(f"{va:08x}: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
