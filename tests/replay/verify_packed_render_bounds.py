"""Replay 00832ab0 and 00832c10, packed renderer bounds tests. Add --bench to compare all three implementations."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00832ab0", "packed_bounds_visible"), ("ps4-0133", "00832c10", "clipped_bounds_visible")]
FILE = "evil/shared/engine/source/engine/gfx/packed_bounds.cpp"
CASES = 100000


def benchmark(call, labels):
    cases, repeats = 101, 100
    timings = (C.c_uint64 * (cases * 3))()
    call.argtypes = [C.c_int, C.c_uint, C.c_uint, C.POINTER(C.c_uint64)]
    call.restype = C.c_uint
    for mode, name in enumerate(labels):
        hits = call(mode, cases, repeats, timings)
        before, faithful, after = [timings[i*cases:(i+1)*cases] for i in range(3)]
        ratio = median(a / b for a, b in zip(before, after))
        times = [round(median(x)/(512*repeats), 2) for x in (before, faithful, after)]
        print(f"{name:12} original, faithful, enhanced {times} ns {ratio:.2f}x {hits=}")


def verify(call, label):
    call.argtypes = [C.c_uint, C.POINTER(C.c_uint), C.c_uint]
    call.restype = C.c_uint
    for mode in (0, 0x40, 0x8000, 0x8040):
        hits = C.c_uint()
        if bad := call(CASES, C.byref(hits), mode):
            raise AssertionError(f"{label} bounds case {bad-1} mode {mode:#x} differs")
        print(f"{label} bounds mode {mode:#x}: {CASES} identical, {hits.value} visible", flush=True)


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("packed_render_bounds_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        if image[0x16633d0:0x16633f0] != struct.pack("<8I", *([0xffffffff] * 3), 0, 0, 0, 0, 0x3f800000):
            raise AssertionError("unexpected center masks")
        if image[0x1663410:0x1663450] != struct.pack("<16I", *([0xffffffff] * 3), 0, 0, 0, 0, 0x3f800000,
                                                    *([0xff7fffff] * 4), *([0x7f7fffff] * 4)):
            raise AssertionError("unexpected center masks or interval limits")
        verify(lib.verify_bounds, "packed")
        verify(lib.verify_clipped, "clipped")
        if bench:
            benchmark(lib.bench_bounds, ("inside", "reject first", "reject last", "mixed"))
            benchmark(lib.bench_clipped, ("inside", "bounds", "parallel", "behind", "mixed"))


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
