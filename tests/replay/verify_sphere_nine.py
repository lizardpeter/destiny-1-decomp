"""Nine-point bounding-sphere override, compared to the pinned original and faithful source."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = []  # The faithful mapping belongs to verify_sphere_fitting.py.
FILE = "evil/shared/engine/source/engine/math/sphere_fitting.cpp"
CASES = 30000


def benchmark(lib):
    cases, repeats = 51, 20
    samples = (C.c_uint64 * (cases * 2))()
    lib.time_spheres.argtypes = [C.c_uint, C.c_uint, C.c_uint, C.POINTER(C.c_uint64)]
    lib.time_spheres.restype = None
    for mode, label in ((0, "box"), (1, "projected"), (2, "cube"), (3, "identical"), (4, "random"), (8, "single")):
        lib.time_spheres(mode, cases, repeats, samples)
        before, after = samples[:cases], samples[cases:]
        ratio = median(a / b for a, b in zip(before, after))
        print(f"{label:12} {median(before)/(128*repeats):7.2f} -> {median(after)/(128*repeats):7.2f} ns, {ratio:.2f}x")


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("sphere_nine_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        guard = C.c_uint64(0x5eb0)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        lib.verify_spheres.argtypes = [C.c_uint]
        lib.verify_spheres.restype = C.c_uint
        for mode in range(3):
            if mode:
                image[0x1ac62b0:0x1ac62c0] = struct.pack("<4I", 0, 0, 0, 0xffffffff)
                image[0x1ac6380:0x1ac6390] = struct.pack("<4f", -1., -1., -1., -1.)
                image[0x1ac63c0:0x1ac63d0] = struct.pack("<4f", .5, .5, .5, .5)
            if mode == 2:
                image[0x1ac63c0:0x1ac63d0] = struct.pack("<4f", .5, .25, .75, .5)
                for va in (0x1612750, 0x1612760):
                    image[va:va+16] = struct.pack("<4f", .25, .5, .125, .75)
            if bad := lib.verify_spheres(CASES):
                raise AssertionError(f"sphere case {bad-1}, tables {mode} differs")
            print(f"sphere table set {mode}: {CASES} cases identical", flush=True)
            if mode == 1 and bench:
                benchmark(lib)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
