"""Replay the mapped pose callback against the executable. Add --bench for timings."""
import ctypes as C
from statistics import median
import struct
import sys

import replay
from verify_bone_chain import setup

CASES = 20_000
FUNCTIONS = [("ps4-0133", "00319f90", "remap_bones")]
PATH = "evil/shared/engine/source/omaha/animation/bone_remap.cpp"


def benchmark(lib, original):
    lib.time_remap.argtypes = [C.c_void_p] + [C.c_uint] * 4 + [C.POINTER(C.c_uint64)]
    lib.time_remap.restype = C.c_bool
    samples = 51
    times = (C.c_uint64 * (2 * samples))()
    print("Bones   Mapping       Median ns before / after   Median paired speedup")
    for n in (1, 2, 4, 8, 25, 40, 128):
        repeats = max(150, 10000 // n)
        for mode, shape in enumerate(("default", "direct", "every fifth", "all", "random", "mixed")):
            if not lib.time_remap(original, n, mode, samples, repeats, times):
                raise AssertionError((n, mode))
            old, new = times[samples:], times[:samples]
            ratio = median(a / b for a, b in zip(old, new))
            print(f"{n:>5}   {shape:<13} {median(old)/repeats:10.1f} {median(new)/repeats:10.1f} {ratio:17.3f}x")


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("bone_remap_probe.cpp", tmp, [PATH, "../enhanced/" + PATH])
        lib.check_remap.argtypes = [C.c_void_p, C.c_uint]
        lib.check_remap.restype = C.c_char_p
        original = image.addr + 0x00319f90
        struct.pack_into("<4I", image.view, 0x01ac62b0, 0, 0, 0, 0)
        if error := lib.check_remap(original, 500):
            raise AssertionError("zero mask: " + error.decode())
        setup(image)
        if error := lib.check_remap(original, CASES):
            raise AssertionError(error.decode())
        print(f"bone remap: {CASES:,} ranges and 500 zero-mask cases matched in both implementations")
        if bench:
            benchmark(lib, original)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
