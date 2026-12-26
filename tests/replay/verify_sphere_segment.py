"""Replay 0064e890 against the executable. Add --bench for miss and early exit timings."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0064e890", "segment_exits_sphere")]
CASES = 100_000
PATH = "evil/shared/engine/source/omaha/objects/sphere_segment.cpp"


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("sphere_segment_probe.cpp", tmp, [PATH, "../enhanced/" + PATH])
        lib.probe_segment.argtypes = [C.c_void_p, C.c_uint, C.POINTER(C.c_uint32)]
        lib.probe_segment.restype = C.c_char_p
        original = image.addr + 0x0064e890
        hits = C.c_uint32()
        for tolerance, cases in (((.01, 0, .001, .0001), 1000), ((.0001,) * 4, CASES)):
            struct.pack_into("<4f", image.view, 0x01ac6320, *tolerance)
            if error := lib.probe_segment(original, cases, C.byref(hits)):
                raise AssertionError(error.decode())
            if not cases // 12 < hits.value < cases * 3 // 4:
                raise AssertionError(f"unexpected hit count: {hits.value}")
        print(f"sphere segment: {CASES:,} cases ({hits.value:,} hits) and 1,000 mixed-tolerance cases identical", flush=True)
        if bench:
            lib.time_segment.argtypes = [C.c_void_p] + [C.c_int] * 4 + [C.POINTER(C.c_uint64)]
            lib.time_segment.restype = C.c_bool
            samples = 61
            times = (C.c_uint64 * (2 * samples))()
            print("spheres    hit index    median ns before / after     paired speedup")
            for n in (0, 1, 2, 4, 8, 12, 16, 32, 64):
                for hit in sorted({-1, 0, 3, 4, n - 1}):
                    if hit >= n:
                        continue
                    repeats = min(10000, 30000 // max(1, n if hit < 0 else hit + 1))
                    if not lib.time_segment(original, n, hit, samples, repeats, times):
                        raise AssertionError((n, hit))
                    old, new = times[samples:], times[:samples]
                    ratio = median(a / b for a, b in zip(old, new))
                    print(f"{n:>7} {hit:>12} {median(old)/repeats:13.2f} {median(new)/repeats:11.2f} {ratio:17.3f}x")


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
