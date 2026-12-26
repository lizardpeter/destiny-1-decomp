"""Convex hull vertex-ID and sphere methods, directly and through the real transform parent."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00c69520", "hull_vertices"), ("ps4-0133", "00c69220", "hull_spheres")]
CASES = 30_000


def main(eboot, bench=False):
    files = ["external_libraries/havok/" + f + ".cpp" for f in ("hull_points", "support_points")]
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("havok_hull_points_probe.cpp", tmp, files + ["../enhanced/" + f for f in files])
        guard = C.c_uint64(0x69520)
        struct.pack_into("<Q", image.view, 0x01a1f100, C.addressof(guard))
        originals = (C.c_void_p * 4)(*(image.addr + va for va in (0x00c69520, 0x00c69220, 0x00c826a0, 0x00c829b0)))
        lib.check_hull_points.argtypes = [C.c_void_p, C.c_uint]
        if error := lib.check_hull_points(originals, CASES):
            raise AssertionError(f"hull point comparison failed ({error})")
        print(f"All 65,536 IDs and {CASES:,} cases each for two methods and two parent calls matched both builds", flush=True)
        if bench:
            lib.time_hull_points.argtypes = [C.c_void_p, C.c_bool, C.c_bool, C.c_int, C.c_int, C.c_int, C.POINTER(C.c_double)]
            samples = 51
            times = (C.c_double * (2 * samples))()
            for spheres in (False, True):
                for parent in (False, True):
                    for n in (1, 2, 3, 4, 7, 8, 16, 32, 64, 128, 256):
                        if lib.time_hull_points(originals, spheres, parent, n, samples, max(256, 24000 // n), times):
                            raise AssertionError(f"timed output differs at {spheres=} {parent=} {n=}")
                        old, new = times[:samples], times[samples:]
                        ratio = median(a / b for a, b in zip(old, new))
                        print(f"{'spheres' if spheres else 'vertices'} {'parent' if parent else 'direct'} "
                              f"{n:3d} {median(old):.2f} -> {median(new):.2f} ns {ratio:.3f}x", flush=True)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
