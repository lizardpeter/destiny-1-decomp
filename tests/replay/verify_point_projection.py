"""Replay camera and world point projections. Add --bench for timings."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "008d3870", "point_to_camera"),
             ("ps4-0133", "008d38c0", "project_camera_point"),
             ("ps4-0133", "01077d80", "project_world_point")]
FILE = "evil/shared/engine/source/engine/gfx/point_projection.cpp"
CASES = 50000


def benchmark(lib):
    samples, repeats = 51, 64
    times = (C.c_uint64 * (3 * samples))()
    lib.bench_projection.argtypes = [C.c_uint, C.c_uint, C.c_uint, C.POINTER(C.c_uint64)]
    lib.bench_projection.restype = None
    for mode, name in enumerate(("camera -Z", "camera +Z", "camera mixed", "world -Z", "world +Z", "world mixed",
                                 "chain -Z", "chain +Z", "chain mixed")):
        lib.bench_projection(mode, samples, repeats, times)
        original, faithful, enhanced = [times[j*samples:(j+1)*samples] for j in range(3)]
        ns = [round(median(t)/(512*repeats), 2) for t in (original, faithful, enhanced)]
        ratio = median(a/b for a, b in zip(original, enhanced))
        print(f"{name:14} original, faithful, enhanced {ns} ns, {ratio:.2f}x")


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("point_projection_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        for offset in (0x1669a60, 0x1669c20):
            if image[offset:offset+64] != struct.pack("<16I", *([0xffffffff]*3), 0, 0, 0, 0, 0x3f800000,
                                                       *([0x7f800000]*4), *([0x7fc00000]*4)):
                raise AssertionError("unexpected W mask or nonfinite constants")
        for offset in (0x1669c60, 0x1669c98):
            if image[offset:offset+4] != struct.pack("<f", 1):
                raise AssertionError("unexpected output W")
        lib.verify_projection.argtypes = [C.c_uint, C.c_uint]
        lib.verify_projection.restype = C.c_uint
        for mode in (0, 0x40, 0x8000, 0x8040):
            if bad := lib.verify_projection(CASES, mode):
                raise AssertionError(f"projection case {bad-1}, mode {mode:#x} differs")
            print(f"projection mode {mode:#x}: {CASES} cases identical", flush=True)
        if bench:
            benchmark(lib)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
