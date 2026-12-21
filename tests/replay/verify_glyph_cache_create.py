"""engine/gfx/glyph_cache.cpp (glyph_cache_create, 008bdc10) against the original (native replay, replay.py).

Every callee is hooked to a recorder (tests/replay/glyph_cache_create_probe.cpp): allocations come from
probe memory or fail, the descriptor init returns a size, none, or only an alignment, and the free of the
cache not installed logs what it was handed. Sizes are random (zero sometimes). Both sides must make the
same calls with the same arguments, return the same and leave the same memory.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "008bdc10", "glyph_cache_create")]
HOOKS = [0x0b4bd0, 0xf83530, 0x0b4c00, 0x7e3a00, 0x0b4a60, 0xf841b0, 0xf7d320, 0x8bdfb0]
CASES = 5000
GUARD = 0x01a1f100


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("glyph_cache_create_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/glyph_cache.cpp",
                                                                  "../enhanced/evil/shared/engine/source/engine/gfx/glyph_cache.cpp"],
                           trap_native=True)
        for f in ("probe_hook", "probe_mem", "probe_mem_size", "probe_cache"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        lib.recon_create.argtypes = [C.c_int32, C.c_int32, C.c_uint32]
        lib.recon_create.restype = C.c_bool
        lib.recon_create_enhanced.argtypes = [C.c_int32, C.c_int32, C.c_uint32]
        lib.recon_create_enhanced.restype = C.c_bool
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)  # (the stack protector's import: a guard value of our own)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            orig = C.CFUNCTYPE(C.c_bool, C.c_int32, C.c_int32, C.c_uint32, C.c_void_p)(mem.addr + 0x8bdc10)
            probe = (C.c_uint8 * lib.probe_mem_size()).from_address(lib.probe_mem())
            log = (C.c_uint64 * 512)()
            rng = random.Random(31)
            installed = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                w, h, n = (0 if rng.random() < 0.1 else rng.randrange(1, 1024) for _ in range(3))
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case(seed)
                    r = orig(w, h, n, lib.probe_cache()) if side == "orig" else lib.recon_create(w, h, n)
                    k = lib.probe_log(log)
                    results.append((bool(r), list(log[:k]), bytes(probe)))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError((case, ra, rb, [hex(x) for x in la][:80], [hex(x) for x in lb][:80],
                                          [hex(i) for i in range(len(ma)) if ma[i] != mb[i]][:8]))
                installed += results[0][0]
            print(f"glyph_cache_create: {CASES} cases identical ({installed} installed)", flush=True)
            # P0078: the enhanced one describes each texture to the native renderer where the original builds its
            # T# and binds memory to it; no T# init (logged 2), memory (5) or base (6) calls
            pm = lib.probe_mem()
            made = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                w, h, n = (0 if rng.random() < 0.1 else rng.randrange(1, 1024) for _ in range(3))
                lib.probe_case(seed)
                r = lib.recon_create_enhanced(w, h, n)
                got = list(log[:lib.probe_log(log)])
                entries, k, allocs = [], 0, []
                sizes = {1: 3, 3: 2, 4: 2, 7: 7, 9: 8}
                while k < len(got) and got[k] != 8:
                    entries.append(got[k:k + sizes[got[k]]]); k += sizes[got[k]]
                if any(e[0] in (2, 5, 6) for e in entries):
                    raise AssertionError(("enhanced: a T# or texture memory call", case, entries))
                creates = [e for e in entries if e[0] == 9]
                if len(creates) != 2 or creates[0][3:7] != [0x800001, w, h, 1] or creates[1][3:7] != [0xFAC70C, n, 1, 1]:
                    raise AssertionError(("enhanced: descriptions", case, creates))
                for c, bpt in zip(creates, (1, 8)):
                    obj = c[1] - 0x1000000000
                    t4 = struct.unpack_from("<Q", bytes(probe), obj + 0x20)[0]
                    if c[7] and t4 != (256 << 32 | ((c[4] * c[5] * bpt) & (2**64 - 1))):
                        raise AssertionError(("enhanced: size", case, hex(t4)))
                    if not c[7] and [3, c[1]] not in entries:
                        raise AssertionError(("enhanced: a refused texture's object not freed", case, entries))
                made += r
            print(f"glyph_cache_create (enhanced): {CASES} cases describe their textures natively ({made} installed)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
