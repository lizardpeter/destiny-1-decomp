"""Differential and optional paired benchmark of enhanced polygon queries, against ps4-0133."""
import ctypes as C
from statistics import median
import struct
import sys

import replay
import verify_polygon_winding as winding

MATH = "../enhanced/evil/shared/engine/source/engine/math/"
FILES = [MATH + "polygon_winding.cpp", MATH + "polygon_queries.cpp", "../tests/replay/polygon_winding_probe.cpp"]
CASES = 20000
FUNCTIONS = []  # Faithful records belong to the corresponding polygon suites.


def benchmark(lib, va):
    cases, repeats = 101, 1000
    samples = (C.c_uint64 * (cases * 2))()
    lib.time_polygon.argtypes = [C.c_uint64, C.c_int, C.c_int, C.c_uint, C.c_int, C.POINTER(C.c_uint64)]
    lib.time_polygon.restype = None
    for size in (3, 4, 6, 16, 64):
        for mode in (0, 1):
            lib.time_polygon(va, size, mode, cases, repeats, samples)
            before, after = samples[:cases], samples[cases:]
            ratio = median(a / b for a, b in zip(before, after))
            print(f"{va:08x} n={size:2} {'outside' if mode else 'nearby ':7} {median(before)/repeats:7.1f} -> {median(after)/repeats:7.1f} ns  {ratio:.2f}x")


def compare(lib, image):
    calls = winding.compare(lib, image)
    lib.compare_polygons.argtypes = [C.c_uint, C.POINTER(C.c_uint64)]
    lib.compare_polygons.restype = C.c_uint
    address = C.c_uint64()
    if bad := lib.compare_polygons(CASES, C.byref(address)):
        raise AssertionError(f"{address.value:08x} differs at polygon {bad-1}")
    return calls + 8 * CASES


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("polygon_batch_probe.cpp", tmp, FILES)
        lib.math_entry.argtypes = [C.c_uint64]
        lib.math_entry.restype = C.c_void_p
        if not lib.math_entry(0x93220):
            raise AssertionError("missing or duplicate strided polygon override")
        calls = compare(lib, image)
        winding.check_boundary(lib, image)
        image[0x1ac6380:0x1ac6390] = struct.pack("<4f", *([-1.] * 4))
        image[0x1ac6320:0x1ac6330] = struct.pack("<4f", *([1e-5] * 4))
        image[0x1ac6330:0x1ac6340] = struct.pack("<4f", *([1e-10] * 4))
        calls += compare(lib, image)
        if bench:
            for _, va, _ in winding.FUNCTIONS:
                benchmark(lib, int(va, 16))
            benchmark(lib, 0x93220)
        for va, step in ((0x16122e0, .5), (0x1612310, 1.), (0x1612430, 1.5)):
            image[va:va+16] = struct.pack("<4I", 0xffffffff, 0xffffffff, 0xffffffff, 0)
            image[va+16:va+32] = struct.pack("<4f", step, -.25, 2., .125)
        image[0x1ac6300:0x1ac6310] = struct.pack("<4f", .5, .25, -.25, 0.)
        image[0x1ac6320:0x1ac6330] = struct.pack("<4f", .75, .25, .5, 0.)
        image[0x1ac6330:0x1ac6340] = struct.pack("<4f", 1., 2., 3., 4.)
        calls += compare(lib, image)
        print(f"enhanced polygon winding: {calls} identical calls", flush=True)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
