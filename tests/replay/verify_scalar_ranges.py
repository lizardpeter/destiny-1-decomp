"""Replay range mapping, quantization, jitter and a three-regime damped update."""
import ctypes as C
import math
import random
import struct
import sys

import replay
from math_replay import MathReplay

F, I, U, P = C.c_float, C.c_int32, C.c_uint8, C.c_void_p
SPECS = [
    ("00090da0", "jittered_sample", F, F, P, I, I),
    ("000915f0", "approach_scalar", F, F, F, F),
    ("00091620", "range_fraction", F, F, F, F),
    ("00091690", "remap_clamped", F, F, F, F, F, F),
    ("00091750", "smooth_cubic_clamped", F, F),
    ("000917c0", "quantize_range", I, F, F, F, I, U, U),
    ("00091850", "dequantize_range", F, F, F, I, I, U, U),
    ("000918e0", "same_range_bin", U, F, F, F, F, I, U, U, U),
    ("00091c60", "damped_scalar_step", None, F, P, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(test):
    rng = random.Random(0x917c0)
    arena = C.create_string_buffer(64)
    base = C.addressof(arena)
    edges = (0., -0., -1., 1., 0.5, 2.0, 0.001, -0.001, 1e-45, -1e-39, 3.4e38, -3.4e38,
             math.inf, -math.inf, math.nan)
    counts = (0, 1, 2, 3, 4, 16, 65535, 65536, -1, 2**31 - 1, -(2**31))
    for i in range(8192):
        arena.raw = rng.randbytes(len(arena))
        x, y, lo, hi, a, b = (rng.uniform(-8, 8) for _ in range(6))
        if i % 4 == 0:
            x = edges[(i // 4) % len(edges)]
        elif i % 4 == 1:
            lo, hi = 0., edges[(i // 4) % len(edges)]
        elif i % 4 == 2:
            x, y = lo, hi
        count = counts[(i // 8) % len(counts)] if i < 4096 else rng.randrange(4, 65536)
        reserve, endpoints, wrap = (i >> 2) & 1, (i >> 3) & 1, (i >> 4) & 1
        if i % 17 == 0:
            reserve = rng.randrange(256)
        levels = count - reserve
        index = rng.choice((0, 1, (levels - 1) // 2, levels - 1, rng.randrange(-100, 100)))
        index = I(index).value
        test.check(arena, "jittered_sample", x, base + 4, index, count)
        test.check(arena, "approach_scalar", x, y, lo)
        test.check(arena, "range_fraction", x, lo, hi)
        test.check(arena, "remap_clamped", lo, hi, a, b, x)
        test.check(arena, "smooth_cubic_clamped", x)
        test.check(arena, "quantize_range", x, lo, hi, count, reserve, endpoints)
        test.check(arena, "dequantize_range", lo, hi, index, count, reserve, endpoints)
        test.check(arena, "same_range_bin", x, y, lo, hi, count, reserve, endpoints, wrap)

        damping = rng.choice((0.5, 0.9, 0.9998999, 0.9999, 1., 1.0001, 1.0001001, 1.25, math.nan))
        if i % 5 == 0:
            b = rng.choice((0., a, 0.0001, -0.0001, math.nan))
        struct.pack_into("<6f", arena, 8, damping, a, b, rng.random(), rng.random(), rng.random())
        struct.pack_into("<2f", arena, 40, rng.uniform(-10, 10), rng.uniform(-10, 10))
        test.check(arena, "damped_scalar_step", y, base + 8, base + 40, base + 44)

    # Exercise the wrapped equality and edge bins explicitly with and without reserved endpoints.
    for ends in (0, 1):
        for wrap in (0, 1):
            for value in (0., 0.12499999, 0.125, 0.12500001, 0.99999994, 1., math.nan):
                test.check(arena, "same_range_bin", value, 1., 0., 1., 8, 0, ends, wrap)
                test.check(arena, "quantize_range", value, 0., 1., 8, 0, ends)
    print(f"scalar ranges: {test.calls} calls matched, result bits and all state")


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("math_entry_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/scalar_ranges.cpp"])
        compare(MathReplay(image, lib, SPECS))


if __name__ == "__main__":
    main(sys.argv[1])
