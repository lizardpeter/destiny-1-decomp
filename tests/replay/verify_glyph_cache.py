"""engine/gfx/glyph_cache.cpp (glyph_cache_upload, 008be050) against the original (native replay, replay.py).

Each case builds a glyph cache in probe memory: a random atlas size (sometimes no rows or no columns), glyph
table size and buffer index, staging copies and target textures with random pitches. The two T# getters
(00057e60, 00f845e0) run as the original's; memcpy is hooked to a recorder that logs and copies. Both sides
must make the same copies and leave the same memory.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "008be050", "glyph_cache_upload")]
MEMCPY = 0x12aa7c0
CASES = 5000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("glyph_cache_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/glyph_cache.cpp"])
        for f in ("probe_hook", "probe_mem", "probe_mem_size", "probe_self"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        with replay.map_image(eboot) as mem:
            hook(mem, MEMCPY, lib.probe_hook())
            orig = C.CFUNCTYPE(None, C.c_void_p)(mem.addr + 0x8be050)
            probe = (C.c_uint8 * lib.probe_mem_size()).from_address(lib.probe_mem())
            log = (C.c_uint64 * (1 << 16))()
            rng = random.Random(31)
            copies = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case(seed)
                    if side == "orig": orig(lib.probe_self())
                    else: lib.recon_upload()
                    n = lib.probe_log(log)
                    results.append((list(log[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError((case, [hex(x) for x in la][:24], [hex(x) for x in lb][:24],
                                          [hex(i) for i in range(len(ma)) if ma[i] != mb[i]][:8]))
                copies += len(results[0][0]) // 4
            print(f"glyph_cache_upload: {CASES} cases identical ({copies} row copies)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
