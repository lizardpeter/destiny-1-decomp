"""Replay 00334a40 on world object bounds. Add --bench for paired times."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

CASES = 50_000
FUNCTIONS = [("ps4-0133", "00334a40", "bound_object")]
PATH = "evil/shared/engine/source/omaha/objects/object_bounds.cpp"


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("object_bounds_probe.cpp", tmp, [PATH, "../enhanced/" + PATH])
        lib.probe_bounds.argtypes = [C.c_void_p, C.c_uint]
        lib.probe_bounds.restype = C.c_char_p
        original = image.addr + 0x00334a40
        bits = 0xffffffff
        struct.pack_into("<4I", image.view, 0x01ac62b0, 0, 0, 0, bits)
        struct.pack_into("<4I", image.view, 0x01ac62f0, bits, bits, bits, 0)
        for va, word in ((0x01ac6340, 0x7f7fffff), (0x01ac6350, 0xff7fffff), (0x01ac63c0, 0x3f000000)):
            struct.pack_into("<4I", image.view, va, *([word] * 4))
        if error := lib.probe_bounds(original, CASES):
            raise AssertionError(error.decode())
        # A mask that shares one low bit with x makes the provisional radius observable.
        struct.pack_into("<4I", image.view, 0x01ac62b0, 1, 0, 0, bits)
        if error := lib.probe_bounds(original, 500):
            raise AssertionError("overlapping masks: " + error.decode())
        struct.pack_into("<4I", image.view, 0x01ac62b0, 0, 0, 0, bits)
        print(f"object bounds: {CASES:,} ranges and 500 mask cases matched in both implementations", flush=True)
        if bench:
            lib.time_bounds.argtypes = [C.c_void_p] + [C.c_int] * 3 + [C.POINTER(C.c_uint64)]
            lib.time_bounds.restype = C.c_bool
            samples = 101
            times = (C.c_uint64 * (2 * samples))()
            for n in (1, 2, 3, 4, 5, 8, 9, 16, 32, 64, 128):
                repeats = min(10000, 30000 // n)
                if not lib.time_bounds(original, n, samples, repeats, times):
                    raise AssertionError(n)
                old, new = times[samples:], times[:samples]
                speedup = median(a / b for a, b in zip(old, new))
                print(f"{n} spheres: {median(old)/repeats:.2f} ns original, "
                      f"{median(new)/repeats:.2f} ns enhanced, median speedup {speedup:.3f}x", flush=True)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
