"""Native replay of scalar vector operations, including in-place and separate destinations."""
import ctypes as C
import math
import random
import struct
import sys

import replay
from math_replay import MathReplay

P, F, D = C.c_void_p, C.c_float, C.c_double
SPECS = [
    ("000a88c0", "perpendicular_xy", P, P, P),
    ("000a8a10", "rotate_about_axis", P, F, F, P, P),
    ("000a9b00", "closest_on_segment", None, P, P, P, P, P),
    ("000a9c50", "rescale_xy", F, P),
    ("000aa760", "set_xy", P, F, F, P),
    ("000aacc0", "normalize_xyz_or", F, P, P),
    ("000ab190", "length_xy_double", D, P),
    ("000ab1b0", "scale_xy", P, F, P, P),
    ("000ab210", "negate_xy", P, P, P),
    ("000ab260", "add_xy", P, P, P, P),
    ("000ab280", "rotate_xy", P, F, F, P, P),
    ("000ab360", "translate_intervals_xy", P, F, F, P),
    ("000ab3c0", "set_yx", P, F, F, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(test):
    rng = random.Random(0xa9c50)
    arena = C.create_string_buffer(128)
    base = C.addressof(arena)
    v, b, origin, out, fraction, pair = (base + pos for pos in (4, 28, 44, 64, 84, 96))
    tiny = (0., -0., 1e-45, 0.00009999999, 0.0001, 0.00010000001)
    special = (0x80000000, 0xff800000, 0x7f800000, 0x7f7fffff, 0x7fc01234, 0xff812345)
    for i in range(4096):
        arena.raw = rng.randbytes(len(arena))
        for offset in (4, 28, 44):
            struct.pack_into("<4f", arena, offset, *(rng.uniform(-50., 50.) for _ in range(4)))
        if i < len(tiny):
            struct.pack_into("<3f", arena, 4, tiny[i], 0., 0.)
        elif i < len(tiny) + 9 * len(special):
            word, lane = divmod(i - len(tiny), 9)
            struct.pack_into("<I", arena, (4, 28, 44)[lane // 3] + lane % 3 * 4, special[word])
        if i < 8:
            x = (0., -0., 5.e-324, 1.e-155, 1.e155, 1.e308, math.inf, math.nan)[i]
            struct.pack_into("<2d", arena, 96, x, x)
        else:
            struct.pack_into("<2d", arena, 96, rng.uniform(-1.e9, 1.e9), rng.uniform(-1.e9, 1.e9))
        s, c = rng.uniform(-3, 3), rng.uniform(-3, 3)
        for dest in (v, out):
            test.check(arena, "perpendicular_xy", v, dest)
            test.check(arena, "negate_xy", v, dest)
            test.check(arena, "scale_xy", s, v, dest)
            test.check(arena, "add_xy", v, b, dest)
            test.check(arena, "rotate_xy", s, c, v, dest)
        test.check(arena, "add_xy", v, b, b)
        test.check(arena, "set_xy", s, c, out)
        test.check(arena, "set_yx", s, c, out)
        test.check(arena, "translate_intervals_xy", s, c, v)
        test.check(arena, "rescale_xy", v)
        test.check(arena, "normalize_xyz_or", v, b)
        test.check(arena, "length_xy_double", pair)
        test.check(arena, "rotate_about_axis", s, c, v, b)
        test.check(arena, "closest_on_segment", b, origin, v, out, fraction)
        test.check(arena, "closest_on_segment", b, origin, v, b, None)
    print(f"vector operations: {test.calls} calls matched, including aliased outputs and return values")


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("math_entry_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/vector_operations.cpp"])
        compare(MathReplay(image, lib, SPECS))


if __name__ == "__main__":
    main(sys.argv[1])
