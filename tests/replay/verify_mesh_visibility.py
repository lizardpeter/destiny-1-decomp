"""Mesh draw visibility and occlusion flags. Add --bench after the pinned executable to time both."""
import ctypes as C
from statistics import median
import sys

import replay

FUNCTIONS = [("ps4-0133", "00844d00", "mesh_visibility"), ("ps4-0133", "00844e40", "mesh_occlusion")]
FILE = "evil/shared/engine/source/engine/gfx/mesh_visibility.cpp"
CASES = 20000


def benchmark(lib, fn, occlusion):
    cases, repeats = 51, 1000
    samples = (C.c_uint64 * (2 * cases))()
    lib.bench_filter.argtypes = [C.c_void_p, C.c_bool, C.c_int, C.c_uint, C.c_uint, C.c_uint, C.POINTER(C.c_uint64)]
    lib.bench_filter.restype = None
    for size in (4, 8, 12, 16, 23, 24, 31, 32, 40, 63, 64, 230, 2048):
        for i, pattern in enumerate(("sequential", "tiny", "random")):
            lib.bench_filter(fn, occlusion, size, i, cases, repeats, samples)
            before, after = samples[:cases], samples[cases:]
            ratio = median(a / b for a, b in zip(before, after))
            print(f"{size:4} {pattern:>10} {median(before)/repeats:8.1f} -> {median(after)/repeats:8.1f} ns {ratio:.2f}x")


def main(eboot, bench=False):
    with replay.tempdir() as tmp:
        lib = replay.build("mesh_visibility_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        lib.verify_filter.argtypes = [C.c_void_p, C.c_bool, C.c_uint]
        lib.verify_filter.restype = C.c_uint
        lib.guard_filter.argtypes = [C.c_void_p, C.c_bool]
        lib.guard_filter.restype = C.c_uint
        with replay.map_image(eboot) as mem:
            for i, (_, va, name) in enumerate(FUNCTIONS):
                fn = mem.addr + int(va, 16)
                if bad := lib.verify_filter(fn, bool(i), CASES):
                    raise AssertionError(f"{name} case {bad - 1} differs")
                if bad := lib.guard_filter(fn, bool(i)):
                    raise AssertionError(f"{name} guard case {bad} differs")
                print(f"{name}: {CASES} randomized and 864 guarded cases identical", flush=True)
                if bench:
                    benchmark(lib, fn, bool(i))


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
