"""Replay Umbra box classification with the original camera and tile routines."""
import ctypes as C
import struct
import sys
from statistics import median

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in (
    ("01220eb0", "depth_any"), ("012210e0", "depth_all"), ("00f587b0", "contains_box"),
    ("00f543c0", "box_any"), ("00f54670", "box_all"), ("00f52740", "classify_box"))]
CASES = 25000


def benchmark(lib):
    lib.time_occlusion.restype = C.c_double
    lib.time_occlusion.argtypes = [C.c_uint, C.c_int, C.c_uint, C.POINTER(C.c_uint)]
    for layout, name in enumerate(("large", "small", "medium", "hidden", "full flag", "all", "any", "6 planes")):
        timings = [[], []]
        for i in range(32):
            checksum = []
            for side in (i % 2, 1 - i % 2):
                result = C.c_uint()
                ns = lib.time_occlusion(layout, 2 * side, 8 if layout in (5, 6) else 64, C.byref(result))
                checksum.append(result.value)
                if i:
                    timings[side].append(ns)
            if checksum[0] != checksum[1]:
                raise AssertionError(f"{name} checksum mismatch")
        ratio = median(a / b for a, b in zip(*timings))
        print(f"{name} {median(timings[0]):.2f} -> {median(timings[1]):.2f} ns {ratio:.3f}x", flush=True)


def main(eboot, bench=False):
    files = [prefix + "external_libraries/umbra/" + name + ".cpp"
             for name in ("occlusion", "portal_coverage") for prefix in ("", "../enhanced/")]
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("occlusion_probe.cpp", tmp, files)
        guard = C.c_uint64(188)
        limits = (C.c_float * 20)()
        limits[8] = 2**-23
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        struct.pack_into("<Q", image.view, 0x1a1ffa8, C.addressof(limits))
        if bad := lib.verify_occlusion(CASES):
            raise AssertionError(f"occlusion mismatch {bad=}")
        print(f"occlusion matched {CASES:,} cases plus pixel sweep", flush=True)
        if bench:
            benchmark(lib)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
