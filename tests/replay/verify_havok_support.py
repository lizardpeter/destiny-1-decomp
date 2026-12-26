"""Havok convex transform shape vertex conversion and collision spheres."""
import ctypes as C
import statistics
import sys

import replay

FUNCTIONS = [("ps4-0133", "00c826a0", "transform_vertices"), ("ps4-0133", "00c829b0", "transform_spheres")]
FILE = "external_libraries/havok/support_points.cpp"
CASES = 30_000


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("havok_support_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        originals = [image.addr + int(va, 16) for _, va, _ in FUNCTIONS]
        lib.compare_support.argtypes = [C.c_void_p, C.c_void_p, C.c_uint]
        if error := lib.compare_support(*originals, CASES):
            raise AssertionError(f"support point comparison failed ({error})")
        print(f"{CASES} cases each for vertices and spheres identical in both implementations")
        if bench:
            lib.time_support.argtypes = [C.c_void_p, C.c_void_p, C.c_bool, C.c_bool, C.c_int, C.c_int]
            lib.time_support.restype = C.c_double
            for sphere in (False, True):
                for n in (0, 1, 2, 3, 4, 8, 16, 64):
                    times = [[], []]
                    for i in range(61):
                        for wide in ((True, False) if i % 2 else (False, True)):
                            times[wide].append(lib.time_support(*originals, wide, sphere, n, max(1500, 30000 // (n + 1))))
                    before, after = map(statistics.median, times)
                    ratio = statistics.median(a / b for a, b in zip(*times))
                    print(f"{'spheres' if sphere else 'vertices'} {n}: {before:.2f} ns original, "
                          f"{after:.2f} ns paired, median speedup {ratio:.2f}x")


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
