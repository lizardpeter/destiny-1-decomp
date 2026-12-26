"""Time the executable and the PC version on identical warm bone ranges.

    python3 tests/replay/bench_bone_chain.py EBOOT
"""
import ctypes as C
from statistics import median
import sys

import replay
from verify_bone_chain import PATH, setup


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("bone_chain_probe.cpp", tmp, [PATH, "../enhanced/" + PATH])
        setup(image)
        lib.time_chain.argtypes = [C.c_void_p] + [C.c_uint] * 4 + [C.POINTER(C.c_uint64)]
        lib.time_chain.restype = C.c_bool
        samples = 51
        times = (C.c_uint64 * (2 * samples))()
        print("Bones   Shape         Median ns before / after   Median paired speedup")
        for n in (1, 4, 8, 25, 40, 128):
            repeats = max(100, 8000 // n)
            for depth, shape in ((1, "siblings"), (0, "binary tree"), (4, "chains of 4"), (256, "chain")):
                if not lib.time_chain(image.addr + 0x0031d650, n, depth, samples, repeats, times):
                    raise AssertionError((n, depth))
                old, new = times[samples:], times[:samples]
                ratio = median(a / b for a, b in zip(old, new))
                print(f"{n:>5}   {shape:<13} {median(old)/repeats:10.1f} {median(new)/repeats:10.1f} {ratio:17.3f}x", flush=True)
                if n == 1:
                    break


if __name__ == "__main__":
    main(sys.argv[1])
