"""engine/tag/tag_object.cpp (tag_object_free, 000cd9e0) against the original (native replay, replay.py).

The allocator calls it makes are patched to the probe's stand-ins (every call logged); the four small-object
containers' descriptors (0254edd0: their ranges), the large-object heap (0254edc0), the container table
(01ad5000), the large-object container index (0254edb8) and the memory-class counters (025799e0) are set at
random. Both sides must make the same calls and leave the counters the same.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "000cd9e0", "tag_object_free")]
CASES = 4000
STUBS = [0x000b0620, 0x000b1fd0, 0x000b1b00, 0x000b1950]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("tag_object_probe.cpp", tmp, ["evil/shared/engine/source/engine/tag/tag_object.cpp",
                                                        "../enhanced/evil/shared/engine/source/engine/tag/tag_object.cpp"])
        for f in ("probe_fn", "probe_log"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_fn.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64]
        for f in ("recon", "recon_enhanced", "recon_expected"):
            getattr(lib, f).argtypes = [C.c_uint64, C.c_uint32]
        with replay.map_image(eboot) as mem:
            for i, stub in enumerate(STUBS):
                mem[stub:stub + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            descs = (C.c_uint8 * (4 * 0x60))()
            orig = C.CFUNCTYPE(None, C.c_uint64, C.c_uint32)(mem.addr + 0xcd9e0)
            counters = slice(0x025799e0, 0x025799e0 + 0x18 * 256 + 0x18)
            rng = random.Random(65)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                obj = 0x600000000 + rng.randrange(1 << 24)
                for k in range(4):
                    struct.pack_into("<Q", mem.view, 0x0254edd0 + k * 0x18,
                                     0 if rng.random() < 0.3 else C.addressof(descs) + k * 0x60)
                    struct.pack_into("<H", mem.view, 0x0254edd0 + k * 0x18 + 8, rng.randrange(0x400))
                    lo = obj + rng.randrange(-(1 << 22), 1 << 22)
                    struct.pack_into("<Q", descs, k * 0x60 + 0x30, lo & 0xffffffffffffffff)
                    size = rng.getrandbits(23)
                    if rng.random() < 0.25 and 0 <= obj - lo < (1 << 32): size = obj - lo + rng.choice([0, 1])  # (the range's end)
                    struct.pack_into("<I", descs, k * 0x60 + 0x50, size)
                struct.pack_into("<Q", mem.view, 0x0254edc0, rng.getrandbits(40))
                struct.pack_into("<H", mem.view, 0x0254edb8, rng.randrange(0x400))
                struct.pack_into("<Q", mem.view, 0x01ad5000, rng.getrandbits(20))
                struct.pack_into("<Q", mem.view, 0x01ad5010, rng.getrandbits(12))
                header = rng.getrandbits(32)
                start = bytes(mem[counters])
                results = []
                for side in ("orig", "recon"):
                    mem[counters] = start
                    lib.probe_case(seed)
                    (orig if side == "orig" else lib.recon)(obj, header)
                    results.append((lib.probe_log(), bytes(mem[counters])))
                if results[0] != results[1]:
                    raise AssertionError((case, hex(obj), hex(header), results[0][0], results[1][0]))
                # the enhanced one also ends a texture's (type 1) native texture (P0086); types 4 and 6 read the
                # object, which is no memory here
                header = (1 if case % 2 else rng.choice([0, 2, 3, 5, 7, 8])) << 24 | header & 0xFFFFFF
                results = []
                for f in (lib.recon_expected, lib.recon_enhanced):
                    mem[counters] = start
                    lib.probe_case(seed)
                    f(obj, header)
                    results.append((lib.probe_log(), bytes(mem[counters])))
                if results[0] != results[1]:
                    raise AssertionError(("enhanced", case, hex(obj), hex(header), results[0][0], results[1][0]))
            print(f"tag_object_free: {CASES} cases identical; enhanced: {CASES} as the original, textures ended natively", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
