"""Convex hull plane clipping, GSK support and the executable's collector path."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00c69610", "cast_hull_ray"), ("ps4-0133", "011e1a40", "gsk_ray_support")]
CASES = 20_000


def main(eboot, bench=False):
    file = "external_libraries/havok/hull_ray.cpp"
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("havok_hull_ray_probe.cpp", tmp, [file, "../enhanced/" + file])
        guard = C.c_uint64(0x69610)
        struct.pack_into("<Q", image.view, 0x01a1f100, C.addressof(guard))
        limits = (C.c_float * 20)()
        limits[8], limits[16] = 2**-23, 3.402823466e38
        struct.pack_into("<Q", image.view, 0x01a1ffa8, C.addressof(limits))
        image.function(0x00c30ad0, None)()
        addresses = (0xc69610, 0x11e1a40, 0xc5dab0)
        calls = (C.c_void_p * len(addresses))(*(image.addr + va for va in addresses))
        lib.check_hull_ray.argtypes = [C.c_void_p, C.c_int]
        if code := lib.check_hull_ray(calls, CASES):
            raise AssertionError(f"hull ray mismatch ({code})")
        print(f"{CASES:,} hull rays, collector calls, and GSK support matched", flush=True)
        if bench:
            benchmark(lib, calls)


def benchmark(lib, calls):
    time = lib.time_hull_ray
    time.restype = C.c_double
    time.argtypes = [C.c_void_p, C.c_int, C.c_int, C.c_bool, C.c_int, C.POINTER(C.c_uint64)]
    for mode, label in enumerate(("planes", "collector", "GSK parent", "GSK support", "reject")):
        for n in (4, 8, 12, 16, 31, 64, 128, 256):
            times = [[], []]
            repeats = max(400, (160000, 160000, 32000, 320000, 100000)[mode] // n)
            for trial in range(31):
                checks = []
                for fast in (trial % 2, 1 - trial % 2):
                    result = C.c_uint64()
                    times[fast].append(time(calls, mode, n, fast, repeats, C.byref(result)))
                    checks.append(result.value)
                if checks[0] != checks[1]:
                    raise AssertionError(f"timed {label} mismatch, {n} vertices")
            a, b = times
            ratio = median(x / y for x, y in zip(a, b))
            print(f"{label:14s} {n:3d} {median(a):.2f} -> {median(b):.2f} ns {ratio:.3f}x", flush=True)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
