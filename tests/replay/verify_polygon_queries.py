"""Replay strided winding, segment intersections, proximity and point-segment distance."""
import ctypes as C
import random
import struct
import sys

import replay
from math_replay import MathReplay

P, I, B = C.c_void_p, C.c_int, C.c_ubyte
SPECS = [
    ("00092ef0", "segment_polygon_fraction", B, P, I, P, P, P),
    ("00093220", "strided_polygon_contains_xy", B, P, P, I, I, P),
    ("000933c0", "polygon_within_radii", B, P, I, P, P),
    ("000a9a80", "point_segment_distance_squared", C.c_float, P, P, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def cases(rng):
    square = [(-1., -1., 0.), (1., -1., 0.), (1., 1., 0.), (-1., 1., 0.)]
    # Zero-length segment starts on the first edge.
    yield square, 4, (0., -1., 0.), (0., -1., 0.)
    for count in (-2147483648, -1, 0, 1, 2, 3, 4):
        for a in (-2., -1., -.99999, 0., .99999, 1., 1.00001, 1.25):
            for b in (-1., 0., 1., 2.):
                yield square, count, (a, b, 0.), (-a, b, 0.)
                yield square, count, (a, b, 0.), (a, -b, 0.)
    for i in range(4096):
        def point():
            return (rng.uniform(-2., 2.), rng.uniform(-2., 2.), 0. if i % 2 else rng.uniform(-2., 2.))
        count = rng.randrange(1, 17)
        vertices = [point() for _ in range(count)]
        start = point()
        if i % 11 == 0:
            start = vertices[0]
        yield vertices, count, start, start if i % 7 == 0 else point()


def compare(lib, image):
    test = MathReplay(image, lib, SPECS)
    rng = random.Random(0x92ef0)
    arena = C.create_string_buffer(1024)
    offset = (-C.addressof(arena) % 16) + 16
    a = C.addressof(arena) + offset
    b, margin, radii, out, vertices, strided = (a + i for i in (16, 32, 48, 64, 80, 352))
    special = (1, 0x80000000, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345)
    for i, (shape, count, start, end) in enumerate(cases(rng)):
        arena.raw = rng.randbytes(len(arena))
        widths = [rng.uniform(-.5, .5) for _ in range(4)] if i % 2 else [.25] * 4
        struct.pack_into("<16f", arena, offset, *start, 1., *end, 1., *widths, *widths)
        for j, v in enumerate(shape):
            for pos in (80 + 16 * j, 352 + 32 * j):
                struct.pack_into("<4f", arena, offset + pos, *v, 1.)
        if 460 <= i < 460 + 20 * len(special):
            case, index = divmod(i - 460, 20)
            where = 4 * index if index < 16 else 80 + 4 * (index - 16)
            struct.pack_into("<I", arena, offset + where, special[case])
        test.check(arena, "segment_polygon_fraction", vertices, count, a, b, out)
        test.check(arena, "polygon_within_radii", vertices, count, a, radii)
        test.check(arena, "strided_polygon_contains_xy", a, margin, count, 16, vertices)
        test.check(arena, "strided_polygon_contains_xy", a, margin, count, 32, strided)
        last = strided + 32 * max(0, count - 1)
        test.check(arena, "strided_polygon_contains_xy", a, margin, count, -32, last)
        test.check(arena, "strided_polygon_contains_xy", a, margin, count, 0, vertices)
        test.check(arena, "point_segment_distance_squared", a, b, vertices, out)
        test.check(arena, "point_segment_distance_squared", a, b, vertices, None)
    return test.calls


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("math_entry_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/polygon_queries.cpp"])
        guard = C.c_uint64(0x92ef0)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        regions = [(0x16105c0, 0x1610660), (0x1610870, 0x16108a0), (0x1ac6280, 0x1ac6390),
                   (0x1612c5c, 0x1612c68), (0x16131a0, 0x16131b0), (0x1a1f100, 0x1a1f108)]
        before = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        if before != [bytes(image[a:b]) for a, b in regions] or guard.value != 0x92ef0:
            raise AssertionError("polygon data changed")
        try:
            image[0x1610870:0x1610880] = struct.pack("<4f", .75, 1.25, 1., 1.5)
            image[0x1610880:0x1610890] = struct.pack("<4f", .125, .25, .375, .5)
            image[0x1ac6320:0x1ac6330] = struct.pack("<4f", .25, .125, .5, .375)
            calls += compare(lib, image)
        finally:
            for (a, b), data in zip(regions, before):
                image[a:b] = data
        print(f"polygon queries: {calls} calls matched, including signed strides and optional fractions")


if __name__ == "__main__":
    main(sys.argv[1])
