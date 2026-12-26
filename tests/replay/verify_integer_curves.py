"""Integer-key curves against the original, with the image's own 000915e0 interpolation on both sides."""
import ctypes as C
import math
import random
import struct
import sys

import replay
from math_replay import MathReplay

P, F = C.c_void_p, C.c_float
SPECS = [
    ("01017530", "integer_float_curve", F, P, F),
    ("01017640", "integer_curve", F, P, F),
    ("01017750", "inverse_integer_curve", F, P, F),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def samples(rng):
    # Empty, one point, repeated endpoints, integer wrap, and coincident float-converted keys.
    special = [[], [(13, 77)], [(1, 1), (1, 1), (4, 4)], [(-2**31, 1), (2**31 - 1, 10)],
               [(1, -2**31), (10, 2**31 - 1)], [(2**24, 10), (2**24 + 1, 20), (2**24 + 2, 30)],
               [(1, 7), (7, 1), (2, 3), (9, 9)], [(-8, -8), (8, 8), (-2, -2), (6, 12)]]
    for points in special:
        for at in (-math.inf, -100., -0., 1., 3.25, 6., 77., 2**24, math.inf, math.nan):
            yield points, at
    for i in range(12288):
        n = rng.randrange(1, 24)
        xs, ys = ([rng.randrange(-100, 100) for _ in range(n)] for _ in range(2))
        if i % 2 == 0:
            xs.sort()
        if i % 3 == 0:
            ys.sort()
        yield list(zip(xs, ys)), rng.choice((rng.uniform(-150., 150.), rng.choice(xs), rng.choice(ys)))


def compare(test):
    rng = random.Random(0x1017530)
    arena = C.create_string_buffer(512)
    header = 240
    curve = C.addressof(arena) + header
    for i, (points, at) in enumerate(samples(rng)):
        arena.raw = rng.randbytes(len(arena))
        start = 16 if i % 2 else 288
        # The low signed dword is the count. Exercise both signs of the relative offset.
        count = (rng.getrandbits(32) << 32) | len(points)
        struct.pack_into("<Qq", arena, header, count, start - header - 24)
        for j, (x, y) in enumerate(points):
            struct.pack_into("<ii", arena, start + 8 * j, x, y)
        test.check(arena, "integer_curve", curve, at)
        test.check(arena, "inverse_integer_curve", curve, at)
        for j, (x, y) in enumerate(points):
            value = y / 7. if i % 6 else rng.choice((math.nan, math.inf, -0., y / 7.))
            struct.pack_into("<if", arena, start + 8 * j, x, value)
        test.check(arena, "integer_float_curve", curve, at)
    struct.pack_into("<qq", arena, header, -1, 0)
    for _, name, *_ in SPECS:
        test.check(arena, name, curve, 0.)
    print(f"integer curves: {test.calls} calls matched, full tag arrays and return bits")


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("math_entry_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/integer_curves.cpp"])
        compare(MathReplay(image, lib, SPECS))


if __name__ == "__main__":
    main(sys.argv[1])
