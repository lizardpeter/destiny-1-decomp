"""Check inverse scale, basis, and translation including in-place operations and trace branches."""
import ctypes as C
import math
import random
import struct
import sys

import replay
from math_replay import MathReplay

P = C.c_void_p
SPECS = [
    ("000a7520", "invert_transform", None, P, P),
    ("000a7930", "basis_to_quaternion", P, P, P),
    ("000a8030", "transform_vector", P, P, P, P),
    ("000a8140", "inverse_transform_point", P, P, P, P),
    ("000a8220", "inverse_transform_vector", P, P, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(test):
    rng = random.Random(0xa7930)
    arena = C.create_string_buffer(176)
    base = C.addressof(arena)
    m, v, out = (base + off for off in (4, 68, 100))
    special_scales = (1., 0., -0., -1., 1.e-45, -1.e-45, .00009999999, -.00009999999,
                      .0001, -.0001, .00010000001, -.00010000001, math.nan, math.inf, -math.inf)
    diagonals = ((1, 1, 1), (1, -1, -1), (-1, 1, -1), (-1, -1, 1),
                 (0, 0, 0), (-1, -1, -1), (0, 0, -1), (0, -1, 0), (-1, 0, 0))
    for i in range(8192):
        arena.raw = rng.randbytes(len(arena))
        if i < len(diagonals):
            x, y, z = diagonals[i]
            basis = [x, 0, 0, 0, y, 0, 0, 0, z]
        else:
            basis = [rng.uniform(-2, 2) for _ in range(9)]
            if i % 19 == 0:
                basis[(i // 19) % 9] = rng.choice((math.nan, math.inf, -math.inf, -0.))
        scale = special_scales[i % len(special_scales)] if i < 4096 else rng.uniform(-20., 20.)
        struct.pack_into("<13f", arena, 4, scale, *basis, *(rng.uniform(-50, 50) for _ in range(3)))
        struct.pack_into("<3f", arena, 68, *(rng.uniform(-50, 50) for _ in range(3)))
        test.check(arena, "invert_transform", m, out)
        test.check(arena, "invert_transform", m, m)
        test.check(arena, "basis_to_quaternion", m + 4, out)
        for name in ("transform_vector", "inverse_transform_point", "inverse_transform_vector"):
            test.check(arena, name, m, v, out)
            test.check(arena, name, m, v, v)
    print(f"inverse transforms: {test.calls} calls matched, all bytes and return values")


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("math_entry_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/inverse_transforms.cpp"])
        compare(MathReplay(image, lib, SPECS))


if __name__ == "__main__":
    main(sys.argv[1])
