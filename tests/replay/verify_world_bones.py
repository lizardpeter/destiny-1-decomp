"""Replay the world pose callback against the executable. Add --bench for timings."""
import ctypes as C
from statistics import median
import struct
import sys

import replay
from verify_bone_chain import setup
from verify_bone_remap import benchmark

CASES = 20_000
FUNCTIONS = [("ps4-0133", "003197a0", "world_bones")]
PATH = "evil/shared/engine/source/omaha/animation/world_bones.cpp"


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("world_bones_probe.cpp", tmp, [PATH, "../enhanced/" + PATH])
        lib.check_remap.argtypes = [C.c_void_p, C.c_uint]
        lib.check_remap.restype = C.c_char_p
        original = image.addr + 0x003197a0
        struct.pack_into("<4I", image.view, 0x01ac62b0, 0, 0, 0, 0)
        if error := lib.check_remap(original, 500):
            raise AssertionError("zero mask: " + error.decode())
        setup(image)
        if error := lib.check_remap(original, CASES):
            raise AssertionError(error.decode())
        print(f"world bones: {CASES:,} ranges and 500 zero-mask cases matched in both implementations")
        lib.world_jobs.argtypes = [C.c_void_p, C.c_int, C.c_int, C.c_uint, C.c_uint, C.POINTER(C.c_uint64)]
        lib.world_jobs.restype = C.c_bool
        for count in (40, 108):
            if not lib.world_jobs(original, count, -1, 500, 0, None):
                raise AssertionError(f"world pose job mismatch for {count} bones")
        print("1,000 world pose jobs with three ranges matched both implementations")
        if bench:
            benchmark(lib, original)
            samples = 51
            times = (C.c_uint64 * (2 * samples))()
            for count in (40, 108):
                for mode, label in ((1, "direct"), (2, "every fifth"), (3, "all"), (5, "mixed")):
                    if not lib.world_jobs(original, count, mode, samples, 200, times):
                        raise AssertionError((count, label))
                    old, new = times[samples:], times[:samples]
                    ratio = median(a / b for a, b in zip(old, new))
                    print(f"job {count} bones {label}: {median(old)/200:.1f} / {median(new)/200:.1f} ns {ratio:.3f}x")


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
