"""Replay 00832a00, the renderer's six-plane bounds test. Add --bench to time both implementations."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00832a00", "render_bounds_visible")]
FILE = "evil/shared/engine/source/engine/gfx/render_bounds.cpp"
CASES = 100000


def benchmark(lib):
    cases, repeats = 101, 100
    timings = (C.c_uint64 * (cases * 2))()
    lib.bench_bounds.argtypes = [C.c_int, C.c_uint, C.c_uint, C.POINTER(C.c_uint64)]
    lib.bench_bounds.restype = C.c_uint
    for mode, name in enumerate(("inside", "reject first", "reject last", "mixed")):
        hits = lib.bench_bounds(mode, cases, repeats, timings)
        before, after = timings[:cases], timings[cases:]
        ratio = median(a / b for a, b in zip(before, after))
        print(f"{name:12} {median(before)/(512*repeats):6.2f} -> {median(after)/(512*repeats):6.2f} ns {ratio:.2f}x {hits=}")


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("render_bounds_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        if image[0x16633b0:0x16633d0] != struct.pack("<8I", *([0xffffffff] * 3), 0, 0, 0, 0, 0x3f800000):
            raise AssertionError("unexpected center masks")
        lib.verify_bounds.argtypes = [C.c_uint, C.POINTER(C.c_uint), C.c_uint]
        lib.verify_bounds.restype = C.c_uint
        for mode in (0, 0x40, 0x8000, 0x8040):
            hits = C.c_uint()
            if bad := lib.verify_bounds(CASES, C.byref(hits), mode):
                raise AssertionError(f"render bounds case {bad-1} mode {mode:#x} differs")
            print(f"render bounds mode {mode:#x}: {CASES} identical, {hits.value} visible", flush=True)
        if bench:
            benchmark(lib)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
