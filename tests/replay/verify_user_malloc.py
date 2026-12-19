"""engine/memory/user_malloc.cpp (the executable's user-malloc hooks 00002450..00002670) against the original
(native replay, replay.py).

The console's import stubs (direct memory, Sony's mspace) are patched to the probe's stand-ins, whose answers
come from the case's seed: the original and the reconstruction must make the same calls (logged), return the
same and leave the heap's globals (01a21610, 01a21618) the same. The enhanced overrides (P0066) are checked
against the original: each allocation hook must hand the PC heap the request the original hands its mspace
(the same operation, pointer, sizes and alignment, in the mspace's argument order resolved) and return its
answer; init and finalize make no console call, leave the globals alone and succeed; the statistics refuse
a request of another size or version as the console's mspace does, and fill the heap's figures otherwise.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in (
    ("00002450", "user_malloc_init"), ("00002510", "user_malloc_finalize"), ("00002550", "user_malloc"),
    ("00002570", "user_free"), ("00002590", "user_calloc"), ("000025b0", "user_realloc"),
    ("000025d0", "user_memalign"), ("000025f0", "user_posix_memalign"), ("00002610", "user_reallocalign"),
    ("00002630", "user_malloc_stats"), ("00002650", "user_malloc_stats_fast"),
    ("00002670", "user_malloc_usable_size"))]
CASES = 6000
GUARD = 0x01a1f100
PHYSICAL, SPACE = 0x01a21610, 0x01a21618
# sceKernelGetDirectMemorySize, AllocateDirectMemory, MapDirectMemory, ReleaseDirectMemory, then
# sceLibcMspace Create, Destroy, Malloc, Free, Calloc, Realloc, Memalign, PosixMemalign, Reallocalign,
# MallocStats, MallocStatsFast, MallocUsableSize (their stubs, in the probe's order)
STUBS = [0x012aa880, 0x012aa890, 0x012aa8a0, 0x012aa8d0, 0x012aa8b0, 0x012aa8c0, 0x012aa8e0, 0x012aa8f0,
         0x012aa900, 0x012aa910, 0x012aa920, 0x012aa930, 0x012aa940, 0x012aa950, 0x012aa960, 0x012aa970]
ADDR = [0x2450, 0x2510, 0x2550, 0x2570, 0x2590, 0x25b0, 0x25d0, 0x25f0, 0x2610, 0x2630, 0x2650, 0x2670]
RESULT_BITS = {0: 32, 1: 32, 3: 0, 7: 32, 9: 32, 10: 32}  # (free returns nothing)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("user_malloc_probe.cpp", tmp, ["evil/shared/engine/source/engine/memory/user_malloc.cpp",
                                                          "../enhanced/evil/shared/engine/source/engine/memory/user_malloc.cpp"])
        for f in ("probe_fn", "probe_log", "probe_heap_log", "probe_stats", "recon"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_fn.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64, C.c_bool]
        lib.recon.argtypes = [C.c_int, C.c_int, C.c_uint64, C.c_uint64, C.c_uint64]
        with replay.map_image(eboot) as mem:
            for i, stub in enumerate(STUBS):
                mem[stub:stub + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            ft = C.CFUNCTYPE(C.c_uint64, C.c_uint64, C.c_uint64, C.c_uint64)
            stats = (C.c_uint8 * 0x28).from_address(lib.probe_stats())
            out_slot = C.c_uint64(0)

            def state():
                return bytes(mem[PHYSICAL:PHYSICAL + 16])

            rng = random.Random(65)
            faithful, enhanced = [0] * 12, [0] * 12
            for case in range(CASES):
                which = case % 12
                seed, phys = rng.getrandbits(64), rng.getrandbits(40) << 16
                space = rng.choice([0, 0x300000000 + (rng.getrandbits(24) << 4)])
                a = rng.choice([0, 1, 16, 24, 0x40, 0x1000, rng.getrandbits(20), rng.getrandbits(64)])
                b = rng.choice([0, 1, 8, 16, 24, 0x40, 0x1000, rng.getrandbits(20)])
                c = rng.choice([0, 1, 8, 16, 0x20, 0x80, rng.getrandbits(16)])
                if which in (3, 5, 8, 11): a = rng.choice([0, 0x300000000 + (rng.getrandbits(28) << 4)])
                if which == 7: a = C.addressof(out_slot)
                if which in (9, 10): a = lib.probe_stats()
                stat_words = (rng.choice([0x28, 0x28, 0x20, 0x30]), rng.choice([1, 1, 0, 2]))
                for succeed in (False, True):
                    results = []
                    for side in ("orig", "recon", "enhanced"):
                        struct.pack_into("<qQ", mem.view, PHYSICAL, phys, space)
                        struct.pack_into("<HH", stats, 0, *stat_words)
                        out_slot.value = 0
                        lib.probe_case(seed, succeed)
                        if side == "orig": r = ft(mem.addr + ADDR[which])(a, b, c)
                        else: r = lib.recon(0 if side == "recon" else 1, which, a, b, c)
                        r &= (1 << RESULT_BITS.get(which, 64)) - 1
                        results.append((r, state(), lib.probe_log(), lib.probe_heap_log(), out_slot.value, bytes(stats)))
                    o, f, e = results
                    if o != f:
                        raise AssertionError(("faithful", case, which, succeed, o, f))
                    faithful[which] += 1
                    if which in (0, 1):
                        # (nothing to set up or tear down on the PC: no console call, the globals untouched)
                        if (e[0], e[1], e[2]) != (0, struct.pack("<qQ", phys, space), 0):
                            raise AssertionError(("enhanced init/finalize", case, which, e))
                    elif which in (9, 10):
                        valid = stat_words == (0x28, 1)
                        fields = struct.unpack_from("<4Q", e[5], 8)
                        if e[0] != (0 if valid else 1) or e[2] != 0 or (valid and fields != (0x5678000, 0x1234000, 0x5678000, 0x1234000)):
                            raise AssertionError(("enhanced stats", case, which, stat_words, e))
                    else:
                        # (the same request reaches the allocator, and its answer comes back)
                        if (o[0], o[3], o[4]) != (e[0], e[3], e[4]) or e[1] != struct.pack("<qQ", phys, space):
                            raise AssertionError(("enhanced", case, which, succeed, o, e))
                    enhanced[which] += 1
            print(f"user-malloc hooks: {CASES} cases, faithful identical {faithful}, enhanced checked {enhanced}", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
