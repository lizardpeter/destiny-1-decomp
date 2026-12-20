"""engine/tag/resource_pool.cpp (resource_pool_destroy, 0006fbc0) against the original (native replay, replay.py).

A random pool table (nodes, occupancy bitmap, descriptors, a datum) is built for each case; 00075860 and
000af8f0 are patched to the probe's stand-ins and the two pool callbacks (01a238f0, 01a238f8) point at the
probe's (sometimes absent; the first sometimes points the table global at a second table, which the
original must read again after them). Both sides must make the same calls and leave both tables, the
descriptors and the datum the same.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0006fbc0", "resource_pool_destroy")]
CASES = 1500
TABLE = 0x402c8
BITMAP = 16384 // 8
STRIDE = 0x40


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("resource_pool_probe.cpp", tmp, ["evil/shared/engine/source/engine/tag/resource_pool.cpp"])
        for f in ("probe_fn", "probe_log"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_fn.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64, C.c_uint64, C.c_bool]
        lib.recon.argtypes = [C.c_uint32]
        with replay.map_image(eboot) as mem:
            for i, stub in enumerate([0x00075860, 0x000af8f0]):
                mem[stub:stub + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            tables = [(C.c_uint8 * TABLE)() for _ in range(2)]
            bitmaps = [(C.c_uint8 * BITMAP)() for _ in range(2)]
            descs = (C.c_uint8 * (16384 * STRIDE))()
            datum = (C.c_uint8 * 0x48)()
            orig = C.CFUNCTYPE(None, C.c_uint32)(mem.addr + 0x6fbc0)
            gaddr = mem.addr + 0x01a238b8
            rng = random.Random(68)
            for case in range(CASES):
                value = (rng.getrandbits(32) & ~0x3fff) | rng.randrange(4096)  # (nodes end at +0x40000: 4,096 pools)
                i = value & 0x3fff
                for t, b in zip(tables, bitmaps):
                    b[:] = bytes(rng.getrandbits(8) for _ in range(BITMAP)) if case % 50 == 0 else bytes(b)
                    struct.pack_into("<Q", t, 0x40010, C.addressof(b))
                    struct.pack_into("<Q", t, 0x402a0, C.addressof(descs))
                    struct.pack_into("<I", t, 0x402b0, STRIDE)
                    if rng.random() < 0.8:  # (the pool live)
                        word = (i >> 5) * 4
                        struct.pack_into("<I", b, word, struct.unpack_from("<I", b, word)[0] | (1 << (value & 31)))
                    for n in {i, rng.randrange(4096), rng.randrange(4096)}:
                        struct.pack_into("<HH", t, n * 0x40 + 0x3c, rng.choice([0xffff, rng.randrange(4096)]),
                                         rng.choice([0xffff, rng.randrange(4096)]))
                e = i * STRIDE
                descs[e:e + STRIDE] = bytes(rng.getrandbits(8) for _ in range(STRIDE))
                struct.pack_into("<Q", descs, e + 0x18, C.addressof(datum))
                datum[:] = bytes(rng.getrandbits(8) for _ in range(0x48))
                cb1 = lib.probe_fn(2) if rng.random() < 0.8 else 0
                cb2 = lib.probe_fn(3) if rng.random() < 0.8 else 0
                swap = rng.random() < 0.3
                start = [bytes(x) for x in tables + bitmaps] + [bytes(descs[e:e + STRIDE]), bytes(datum)]
                results = []
                for side in ("orig", "recon"):
                    for x, v in zip(tables + bitmaps, start[:4]): x[:] = v
                    descs[e:e + STRIDE] = start[4]
                    datum[:] = start[5]
                    struct.pack_into("<Q", mem.view, 0x01a238b8, C.addressof(tables[0]))
                    struct.pack_into("<QQ", mem.view, 0x01a238f0, cb1, cb2)
                    lib.probe_case(gaddr, C.addressof(tables[1]), swap)
                    (orig if side == "orig" else lib.recon)(value)
                    results.append((lib.probe_log(), [bytes(x) for x in tables + bitmaps], bytes(descs[e:e + STRIDE]), bytes(datum),
                                    struct.unpack_from("<Q", mem.view, 0x01a238b8)[0]))
                if results[0] != results[1]:
                    raise AssertionError((case, hex(value), results[0][0], results[1][0]))
            print(f"resource_pool_destroy: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
