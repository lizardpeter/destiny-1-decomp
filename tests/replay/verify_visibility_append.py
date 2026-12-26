"""Visibility list insertion via both original callers. Add --bench for whole-function timings."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00837380", "visibility_append"), ("ps4-0133", "0083eb90", "visibility_store_item"),
             ("ps4-0133", "00813000", "visibility_eye_distance"), ("ps4-0133", "00837530", "visibility_choose_list"),
             ("ps4-0133", "00837360", "visibility_secondary")]
FILE = "evil/shared/engine/source/engine/gfx/visibility_append.cpp"
CASES = 30000


def benchmark(lib):
    cases, repeats = 81, 80
    samples = (C.c_uint64 * (cases * 3))()
    lib.time_append.argtypes = [C.c_uint, C.c_uint, C.c_uint, C.POINTER(C.c_uint64)]
    lib.time_append.restype = C.c_uint
    for mode, label in enumerate(("plain", "distance", "reject", "mixed")):
        accepted = lib.time_append(mode, cases, repeats, samples)
        original, faithful, enhanced = [samples[i*cases:(i+1)*cases] for i in range(3)]
        times = [round(median(x)/(128*repeats), 2) for x in (original, faithful, enhanced)]
        ratio = median(a / b for a, b in zip(original, enhanced))
        print(f"{label:10} {accepted}/128 original, faithful, enhanced {times} ns, {ratio:.2f}x")


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("visibility_append_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        guard = C.c_uint64(0x37380)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        lib.verify_store.argtypes = [C.c_uint]
        lib.verify_store.restype = C.c_uint
        if bad := lib.verify_store(CASES):
            raise AssertionError(f"visibility store case {bad-1} differs")
        print(f"visibility store: {CASES} cases identical", flush=True)
        lib.verify_append.argtypes = [C.c_uint, C.POINTER(C.c_uint)]
        lib.verify_append.restype = C.c_uint
        accepted = C.c_uint()
        if bad := lib.verify_append(CASES, C.byref(accepted)):
            raise AssertionError(f"append case {bad-1} differs")
        print(f"visibility append: {CASES} cases identical, {accepted.value} accepted", flush=True)
        if bench:
            benchmark(lib)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
