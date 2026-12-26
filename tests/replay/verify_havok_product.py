"""Havok transform composition and in-place post-multiplication. Add --bench for paired timings."""
import ctypes as C
from statistics import median
import sys

import replay

FUNCTIONS = [("ps4-0133", "00c32d80", "transform_product"), ("ps4-0133", "00c32e60", "transform_post_multiply")]
FILE = "external_libraries/havok/transform_product.cpp"
CASES = 100_000


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("havok_product_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        original = [image.addr + int(va, 16) for _, va, _ in FUNCTIONS]
        lib.check_product.argtypes = [C.c_void_p, C.c_void_p, C.c_uint]
        if error := lib.check_product(*original, CASES):
            raise AssertionError(f"Havok product case {error - 1} failed")
        print(f"{CASES:,} product and post-multiply cases each identical in both builds", flush=True)
        if bench:
            lib.time_product.argtypes = [C.c_void_p, C.c_void_p, C.c_int, C.c_int, C.c_int, C.POINTER(C.c_double)]
            samples = 81
            times = (C.c_double * (2 * samples))()
            for mode, name in enumerate(("separate", "right", "post", "right-chain", "post-chain")):
                if lib.time_product(*original, mode, samples, 30000, times):
                    raise AssertionError(f"timed output differs at {name}")
                old, new = times[:samples], times[samples:]
                ratio = median(a / b for a, b in zip(old, new))
                print(f"{name:12} {median(old):.2f} -> {median(new):.2f} ns {ratio:.3f}x", flush=True)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
