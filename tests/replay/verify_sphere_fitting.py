"""Differential tests for sphere seeds, expansion and the two XY tangent outputs."""
import ctypes as C
import random
import struct
import sys

import replay
from math_replay import MathReplay

P = C.c_void_p
SPECS = [
    ("000a5eb0", "fit_bounding_sphere", None, P, P, C.c_int),
    ("000a6310", "sphere_tangents_xy", None, P, P, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def fit_cases(rng):
    single = [(1., 2., 3., 4.)]
    for count in (-2147483648, -1, 0, 1):
        yield single, count
    # The diagonal pair is longest but neither point is an axis extreme.
    axes = [(float(i == 0) * sign, float(i == 1) * sign, float(i == 2) * sign, 1.)
            for i in range(3) for sign in (1., -1.)]
    for count in (2, 3, 6, 17, 999, 1000, 1001, 1200):
        yield single * count, count
        cloud = axes + [(-.9, -.9, -.9, 1.), (.9, .9, .9, 1.)]
        yield (cloud + [(0., 0., 0., 1.)] * count)[:count], count
        yield [tuple(rng.choice((-1., 0., 1.)) for _ in range(4)) for _ in range(count)], count
    for i in range(1536):
        count = rng.randrange(2, 25) if i % 128 else 1001
        yield [tuple(rng.uniform(-20., 20.) for _ in range(4)) for _ in range(count)], count


def compare(lib, image):
    test = MathReplay(image, lib, SPECS)
    rng = random.Random(0xa5eb0)
    special = (1, 0x80000000, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345)
    for i, (cloud, count) in enumerate(fit_cases(rng)):
        arena = C.create_string_buffer(len(cloud) * 16 + 80)
        arena.raw = rng.randbytes(len(arena))
        start = (-C.addressof(arena) % 16) + 16
        out = C.addressof(arena) + start
        points = out + 16
        for j, p in enumerate(cloud):
            struct.pack_into("<4f", arena, start + 16 + j * 16, *p)
        if 40 <= i < 40 + 8 * len(special):
            case, index = divmod(i - 40, 8)
            struct.pack_into("<I", arena, start + 16 + index * 4, special[case])
        test.check(arena, "fit_bounding_sphere", out, points if count else None, count)
        if count > 1:
            test.check(arena, "fit_bounding_sphere", points + (count - 1) * 16, points, count)

    arena = C.create_string_buffer(128)
    start = (-C.addressof(arena) % 16) + 16
    sphere = C.addressof(arena) + start
    point, left, right = (sphere + i for i in (16, 32, 48))
    boundary = (0., 1.e-8, -1., .99999994, 1., 1.0000001, 2., 5.)
    for i in range(4096):
        arena.raw = rng.randbytes(len(arena))
        if i < len(boundary) ** 2:
            j, k = divmod(i, len(boundary))
            values = [0., 0., 2., boundary[j], boundary[k], 0., -1., 1.]
        else:
            values = [rng.uniform(-10., 10.) for _ in range(8)]
        struct.pack_into("<8f", arena, start, *values)
        if 64 <= i < 64 + 8 * len(special):
            case, index = divmod(i - 64, 8)
            struct.pack_into("<I", arena, start + index * 4, special[case])
        for a, b in ((left, right), (left, left), (point, right), (sphere, point)):
            test.check(arena, "sphere_tangents_xy", sphere, point, a, b)
    return test.calls


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("math_entry_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/sphere_fitting.cpp"])
        guard = C.c_uint64(0x5eb0)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        regions = [(0x1612750, 0x1612820), (0x1612880, 0x1612884), (0x1ac62b0, 0x1ac63d0),
                   (0x1a1f100, 0x1a1f108)]
        before = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        if before != [bytes(image[a:b]) for a, b in regions] or guard.value != 0x5eb0:
            raise AssertionError("sphere data changed")
        try:
            for va in (0x1612750, 0x1612760, 0x16127c0, 0x16127e0, 0x16127f0, 0x1612800, 0x1612810):
                image[va:va+16] = struct.pack("<4f", .25, .5, .125, .75)
            image[0x1612880:0x1612884] = struct.pack("<f", -.75)
            image[0x1ac63c0:0x1ac63d0] = struct.pack("<4f", .5, .25, .75, .5)
            calls += compare(lib, image)
        finally:
            for (a, b), data in zip(regions, before):
                image[a:b] = data
        print(f"sphere fitting: {calls} calls matched, including large clouds and aliased outputs")


if __name__ == "__main__":
    main(sys.argv[1])
