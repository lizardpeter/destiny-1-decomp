"""Replay hkpConvexVerticesShape support queries and optionally time repeated directions."""
import ctypes as C
import random
from statistics import median
import sys

import replay

FUNCTIONS = [("ps4-0133", "00c693e0", "supporting_vertex")]
FILE = "external_libraries/havok/convex_vertices.cpp"
CASES = 60_000


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("havok_convex_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        original = image.addr + 0x00c693e0
        lib.compare_hull.argtypes = [C.c_void_p, C.c_uint]
        if error := lib.compare_hull(original, CASES):
            raise AssertionError(f"Havok support query failed case {error - 1}")
        print(f"{CASES:,} supporting vertices matched the original in both builds", flush=True)
        if bench:
            lib.time_hull.argtypes = [C.c_void_p, C.c_int, C.c_int, C.c_int, C.c_void_p]
            lib.time_hull.restype = C.c_double
            rng = random.Random(0xc693e0)
            buf = C.create_string_buffer(64 * 16 + 15)
            output = (C.addressof(buf) + 15) & ~15
            print("Vertices   Original ns   Faithful ns   Enhanced ns   Original/enhanced   Faithful/enhanced")
            for groups in (1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14, 15, 16, 32, 64, 128, 256):
                times = [[], [], []]
                results = set()
                for _ in range(61):
                    for kind in rng.sample(range(3), 3):
                        ns = lib.time_hull(original, kind, groups, max(512, 24000 // groups), output)
                        if ns <= 0:
                            raise AssertionError(f"timing failed at {groups} groups")
                        times[kind].append(ns)
                        results.add(C.string_at(output, 64 * 16))
                if len(results) != 1:
                    raise AssertionError(f"timed outputs differ at {groups} groups")
                a, b, c = map(median, times)
                old, stock = (median(x / y for x, y in zip(t, times[2])) for t in times[:2])
                print(f"{4 * groups:8} {a:13.2f} {b:13.2f} {c:13.2f} {old:18.2f}x {stock:18.2f}x", flush=True)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
