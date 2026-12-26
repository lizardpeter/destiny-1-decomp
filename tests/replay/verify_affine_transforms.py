"""Native replay of 3D transforms, axis construction, rotation and projection."""
import ctypes as C
import random
import struct
import sys

import replay
from math_replay import MathReplay

P, F = C.c_void_p, C.c_float
SPECS = [
    ("000a7690", "transform_from_axes", None, P, P, P),
    ("000a7b00", "transform_from_origin_axes", None, P, P, P, P),
    ("000a7d00", "compose_transforms", None, P, P, P),
    ("000a7fb0", "transform_point", P, P, P, P),
    ("000a80c0", "transform_direction", P, P, P, P),
    ("000a8350", "basis_from_axes", P, P, P, P),
    ("000a8900", "mix_axis_cross", None, F, F, P, P),
    ("000a8980", "mix_axis_pair", None, F, F, P, P),
    ("000a95a0", "split_along_axis", None, P, P, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(test):
    rng = random.Random(0xa7d00)
    arena = C.create_string_buffer(0x100)
    base = C.addressof(arena)
    # None of the triples or matrices need sixteen-byte alignment.
    a, b, out, across = (base + x for x in (4, 72, 148, 212))
    special = (0, 0x80000000, 1, 0x80000001, 0x7f7fffff, 0xff7fffff,
               0x7f800000, 0xff800000, 0x7fc12345, 0xff812345)
    for i in range(4096):
        arena.raw = rng.randbytes(len(arena))
        for pos in (4, 72):
            struct.pack_into("<13f", arena, pos, *(rng.uniform(-16, 16) for _ in range(13)))
        if i < 2:
            struct.pack_into("<13f", arena, 4, 1, 1, 0, 0, 0, 1, 0, 0, 0, 1, -2, 0, 3)
            struct.pack_into("<3f", arena, 72, 0, 0, i)
        elif i - 2 < 26 * len(special):
            word, index = divmod(i - 2, 26)
            struct.pack_into("<I", arena, (4 if index < 13 else 72) + 4 * (index % 13), special[word])
        s, c = [(0, 1), (1, 0), (-1, 0), (0, -1), (rng.uniform(-2, 2), rng.uniform(-2, 2))][min(i, 4)]
        test.check(arena, "transform_from_axes", out, a, b)
        test.check(arena, "transform_from_origin_axes", out, a + 12, a, b)
        test.check(arena, "transform_from_origin_axes", out, out + 40, a, b)
        test.check(arena, "basis_from_axes", out, a, b)
        for dest in (out, a, b):
            test.check(arena, "compose_transforms", a, b, dest)
        for name in ("transform_point", "transform_direction"):
            test.check(arena, name, a, b, out)
            test.check(arena, name, a, b, b)
        test.check(arena, "mix_axis_cross", s, c, a, b)
        test.check(arena, "mix_axis_pair", s, c, a, b)
        test.check(arena, "split_along_axis", a, b, out, across)
        test.check(arena, "split_along_axis", a, b, out, a)
    print(f"affine transforms: {test.calls} calls matched, full arena and return values")


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("math_entry_probe.cpp", tmp,
                           ["evil/shared/engine/source/engine/math/affine_transforms.cpp"])
        compare(MathReplay(image, lib, SPECS))


if __name__ == "__main__":
    main(sys.argv[1])
