"""Compare scalar direction bases, fallback axis selection, cone limits and optional outputs."""
import ctypes as C
import math
import random
import struct
import sys

import replay
from math_replay import MathReplay

P, F = C.c_void_p, C.c_float
SPECS = [
    ("000a8ad0", "perpendicular_from_xy", P, P, P),
    ("000a8be0", "basis_from_forward", None, P, P, P, P, P),
    ("000a8ef0", "basis_from_up", None, P, P, P, P, P),
    ("000a9290", "limit_direction_angle", C.c_ubyte, F, F, P, P, P),
    ("000a94f0", "split_axis_projection", None, P, P, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def cases(rng):
    vectors = [(0., 0., 0.), (1., 0., 0.), (0., 1., 0.), (0., 0., 1.), (-1., -0., 0.),
               (0., 0., -1.), (0., -1., 0.), (1., 1., 1.), (.00009999, 0., 0.),
               (.0001, 0., 0.), (.00010001, 0., 0.), (1., .0001, 0.), (.0001, 0., 1.)]
    for a in vectors:
        for b in vectors:
            yield a, b, 1., 0.
            yield a, b, 0., 1.
    for i in range(4096):
        a = [rng.uniform(-2., 2.) for _ in range(3)]
        b = [rng.uniform(-2., 2.) for _ in range(3)]
        if i % 7 == 0:
            b = [-x for x in a]
        angle = rng.uniform(0., math.pi)
        yield a, b, math.sin(angle), math.cos(angle)


def compare(lib, image, axes):
    test = MathReplay(image, lib, SPECS)
    rng = random.Random(0xa8be0)
    arena = C.create_string_buffer(192)
    base = C.addressof(arena)
    a, b, x, y, z = (base + offset for offset in (16, 32, 48, 64, 80))
    # Recreate the four data relocations for this isolated replay.
    for j, va in enumerate((0x1905108, 0x1905118, 0x1905120, 0x1905130)):
        struct.pack_into("<Q", image.view, va, base + 112 + 16 * j)
    special = (1, 0x80000000, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345)
    for i, (forward, up, sine, cosine) in enumerate(cases(rng)):
        arena.raw = rng.randbytes(len(arena))
        for j, axis in enumerate(axes):
            struct.pack_into("<3f", arena, 112 + 16 * j, *axis)
        struct.pack_into("<3f", arena, 16, *forward)
        struct.pack_into("<3f", arena, 32, *up)
        if 350 <= i < 350 + 6 * len(special):
            case, j = divmod(i - 350, 6)
            struct.pack_into("<I", arena, 16 + 16 * (j // 3) + 4 * (j % 3), special[case])
        test.check(arena, "perpendicular_from_xy", a, x)
        test.check(arena, "perpendicular_from_xy", a, a)
        for name in ("basis_from_forward", "basis_from_up"):
            test.check(arena, name, a, b, x, y, z)
            test.check(arena, name, a, b, a, y, b)
        test.check(arena, "limit_direction_angle", sine, cosine, a, b, x)
        test.check(arena, "limit_direction_angle", sine, cosine, a, b, a if i % 2 else b)
        for residual, projection in ((x, y), (x, None), (None, y), (None, None), (a, b), (x, a)):
            test.check(arena, "split_axis_projection", a, b, residual, projection)
    return test.calls


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("math_entry_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/direction_basis.cpp"])
        guard = C.c_uint64(0xa8be0)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        regions = [(0x1612b34, 0x1612b94), (0x1612ff0, 0x1613080), (0x1a1f100, 0x1a1f108)]
        before = [bytes(image[a:b]) for a, b in regions]
        slots = bytes(image[0x1905108:0x1905138])
        axes = [(1., 0., 0.), (0., 0., 1.), (-1., 0., 0.), (0., 0., -1.)]
        try:
            calls = compare(lib, image, axes)
            if before != [bytes(image[a:b]) for a, b in regions] or guard.value != 0xa8be0:
                raise AssertionError("basis data changed")
            for j, va in enumerate((0x1612b34, 0x1612b3c, 0x1612b44, 0x1612b8c)):
                image[va:va+8] = struct.pack("<2f", .1 + j * .025, 1.25 + j * .125)
            calls += compare(lib, image, [(z, x, y) for x, y, z in axes])
        finally:
            image[0x1905108:0x1905138] = slots
            for (a, b), data in zip(regions, before):
                image[a:b] = data
        print(f"direction bases: {calls} calls matched, including fallback axes and in-place outputs")


if __name__ == "__main__":
    main(sys.argv[1])
