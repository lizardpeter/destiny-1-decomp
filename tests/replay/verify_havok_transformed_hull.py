"""P0167 with the original transformed-shape parent. Add --bench for parent + child timings."""
import ctypes as C
import random
from statistics import median
import struct
import sys

import replay
from verify_havok_convex import FILE

FUNCTIONS = []  # Integration coverage only. The parent is still the executable.
CASES = 4_096  # hulls, each queried along 64 directions


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("havok_transformed_hull_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        guard = C.c_uint64(0x5151)
        struct.pack_into("<Q", image.view, 0x01a1f100, C.addressof(guard))
        parent, child = image.addr + 0x00c82520, image.addr + 0x00c693e0
        lib.check_transformed.argtypes = [C.c_void_p, C.c_void_p, C.c_uint]
        if error := lib.check_transformed(parent, child, CASES):
            raise AssertionError(f"transformed hull replay failed ({error})")
        print(f"{64 * CASES:,} transformed hull queries matched the executable in both builds", flush=True)
        if bench:
            lib.time_transformed.argtypes = [C.c_void_p, C.c_void_p, C.c_int, C.c_int, C.c_int]
            lib.time_transformed.restype = C.c_double
            rng = random.Random(0xc82520)
            print("Vertices   Original ns   Faithful ns   Enhanced ns   Original/enhanced   Faithful/enhanced")
            for groups in (1, 2, 4, 8, 12, 13, 16, 32, 64, 128, 256):
                times = [[], [], []]
                for _ in range(51):
                    for kind in rng.sample(range(3), 3):
                        ns = lib.time_transformed(parent, child, kind, groups, max(1024, 32000 // (groups + 8)))
                        if ns <= 0:
                            raise AssertionError(f"timed output mismatch at {groups} groups, kind {kind}")
                        times[kind].append(ns)
                a, b, c = map(median, times)
                old, stock = (median(x / y for x, y in zip(t, times[2])) for t in times[:2])
                print(f"{4 * groups:8} {a:13.2f} {b:13.2f} {c:13.2f} {old:18.2f}x {stock:18.2f}x", flush=True)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
