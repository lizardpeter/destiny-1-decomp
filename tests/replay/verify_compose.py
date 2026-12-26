"""P0166 differential checks. Add --bench to time 52-byte transform composition."""
import ctypes as C
from statistics import median
import sys

import replay

# The existing verify_affine_transforms checks the faithful reconstruction.
FUNCTIONS = []
CASES = 100_000


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("compose_probe.cpp", tmp, [
            "../enhanced/evil/shared/engine/source/engine/math/affine_transforms.cpp"])
        original = image.addr + 0xa7d00
        lib.check_compose.argtypes = [C.c_void_p, C.c_uint]
        lib.check_compose.restype = C.c_char_p
        if error := lib.check_compose(original, CASES):
            raise AssertionError(error.decode())
        print(f"compose_transforms: {CASES:,} complete arenas matched", flush=True)
        if bench:
            lib.time_compose.argtypes = [C.c_void_p, C.c_bool]
            lib.time_compose.restype = C.c_double
            for in_place in (False, True):
                old, new = [], []
                for i in range(81):
                    for j in (i % 2, 1 - i % 2):
                        (old, new)[j].append(lib.time_compose((original, None)[j], in_place))
                ratio = median(a / b for a, b in zip(old, new))
                print(f"{in_place=}: {median(old):.2f} ns to {median(new):.2f} ns, median paired speedup {ratio:.2f}x")


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
