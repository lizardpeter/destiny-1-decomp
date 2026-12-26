"""Replay basis construction and offsets with original normalization, including degenerate directions."""
import ctypes as C
import random
import struct
import sys

import replay
from math_replay import MathReplay

P = C.c_void_p
SPECS = [
    ("000983a0", "packed_basis_from_forward", None, P, P, P, P, P),
    ("000985f0", "packed_basis_from_up", None, P, P, P, P, P),
    ("00099930", "vertical_lateral_offset", None, P, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(lib, image):
    test = MathReplay(image, lib, SPECS)
    rng = random.Random(0x983a0)
    arena = C.create_string_buffer(128)
    offset = (-C.addressof(arena) % 16) + 16
    a, b, first, second, third = (C.addressof(arena) + offset + 16 * i for i in range(5))
    vectors = [(0., 0., 0., 0.), (1., 0., 0., 0.), (0., 1., 0., 1.), (0., 0., 1., -1.),
               (-1., -0., 0., 1.), (0., 0., -1., 0.), (.0001, 0., 0., 0.), (.00010001, 0., 0., 0.),
               (.0001, 0., 1., 0.), (.00010001, 0., 1., 0.), (1., .0001, 0., 0.), (1., 0., .015, 0.)]
    special = (1, 0x80000000, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345)
    for i in range(4096):
        arena.raw = rng.randbytes(len(arena))
        if i < len(vectors) ** 2:
            j, k = divmod(i, len(vectors))
            values = [*vectors[j], *vectors[k]]
        else:
            values = [rng.uniform(-5., 5.) for _ in range(8)]
            if i % 4 == 0:
                values[4:] = [-v for v in values[:4]]
        struct.pack_into("<8f", arena, offset, *values)
        if 150 <= i < 150 + 8 * len(special):
            case, index = divmod(i - 150, 8)
            struct.pack_into("<I", arena, offset + index * 4, special[case])
        for name in ("packed_basis_from_forward", "packed_basis_from_up"):
            test.check(arena, name, a, b, first, second, third)
            test.check(arena, name, a, b, a, second, b)
            test.check(arena, name, a, b, b, second, a)
        test.check(arena, "vertical_lateral_offset", a, b, first)
        test.check(arena, "vertical_lateral_offset", a, b, a if i % 2 else b)
    return test.calls


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("math_entry_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/packed_basis.cpp"])
        guard = C.c_uint64(0x983a0)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        regions = [(0x16112f0, 0x1611380), (0x1611630, 0x16116e0), (0x1ac6320, 0x1ac6390),
                   (0x1a1f100, 0x1a1f108)]
        before = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        if before != [bytes(image[a:b]) for a, b in regions] or guard.value != 0x983a0:
            raise AssertionError("basis data changed")
        try:
            for va in (0x16112f0, 0x1611310, 0x1611340, 0x1611360, 0x1611630, 0x1611640):
                image[va:va+16] = struct.pack("<4f", .125, -.25, .375, .5)
            for va, value in ((0x1611690, .5), (0x1611694, .75), (0x16116a0, -1.)):
                image[va:va+4] = struct.pack("<f", value)
            image[0x1ac6320:0x1ac6330] = struct.pack("<4f", .1, .25, .5, .125)
            calls += compare(lib, image)
        finally:
            for (a, b), data in zip(regions, before):
                image[a:b] = data
        print(f"packed basis: {calls} calls matched, including aliases and near-parallel directions")


if __name__ == "__main__":
    main(sys.argv[1])
