"""Replay packed winding masks and box/prism overlap on simple and degenerate polygons."""
import ctypes as C
import random
import struct
import sys

import replay
from math_replay import MathReplay

P = C.c_void_p
SPECS = [("000a4020", "box_overlaps_polygon_prism", C.c_ubyte, P, P, C.c_int, P)]
FUNCTIONS = [
    ("ps4-0133", "000a3cc0", "polygon_winding_mask"),
    ("ps4-0133", "000a3e40", "polygon_winding_margin_mask"),
    ("ps4-0133", SPECS[0][0], SPECS[0][1]),
]


def cases(rng):
    square = [(-1., -1.), (1., -1.), (1., 1.), (-1., 1.)]
    # Overlap only at a noninitial corner. The original retries corner zero.
    yield (-.5, -2.), (.5, 0.), square, 4
    for shape in (square, square[::-1], square * 2, square + square[::-1],
                  [square[i] for i in (0, 2, 1, 3)], square + [(-1., 1.), (0., 0.)],
                  [(0., 0.), (1.e-6, 0.), (1.e-6, 1.e-6)], square[:2], square[:1]):
        for x in (-1.0000001, -1., -0., 1.e-7, 0.99999994, 1., 1.0000001):
            for y in (-1., 0., 1.):
                yield (x, y), (x + .5, y + .5), shape, len(shape)
    for count in (-2147483648, -1, 0):
        yield (0., 0.), (1., 1.), square, count
    for _ in range(8192):
        count = rng.randrange(1, 32)
        def point():
            return (rng.uniform(-5., 5.), rng.uniform(-5., 5.))
        yield point(), point(), [point() for _ in range(count)], count


def compare(lib, image):
    test = MathReplay(image, lib, SPECS)
    call = lib.winding_call
    call.argtypes = [P, P, P, C.c_int, P, P]
    call.restype = None
    rng = random.Random(0xa3cc0)
    arena = C.create_string_buffer(640)
    start = (-C.addressof(arena) % 16) + 16
    bounds = C.addressof(arena) + start
    margin, height, out, vertices = (bounds + i for i in (32, 48, 64, 80))
    pairs = []
    for (_, va, name), parameter in zip(FUNCTIONS[:2], (None, margin)):
        entry = lib.math_entry(int(va, 16))
        if not entry:
            raise AssertionError(f"missing or duplicate entry for {name}")
        pairs.append((name, image.addr + int(va, 16), entry, parameter))
    special = (1, 0x80000000, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345)
    for i, (a, b, shape, count) in enumerate(cases(rng)):
        arena.raw = rng.randbytes(len(arena))
        z = (0., 1., -2., 1.01, -2.01)[i % 5] if i else 0.
        h = [1.] * 4 if i % 4 == 0 else [rng.uniform(-1., 3.) for _ in range(4)]
        tol = [0., .01, -.1, 1.] if i % 2 else [rng.uniform(-.5, .5) for _ in range(4)]
        struct.pack_into("<16f", arena, start, *a, -1., 1., *b, 1., 1., *tol, *h)
        for j, (x, y) in enumerate(shape):
            struct.pack_into("<4f", arena, start + 80 + j * 16, x, y, z, 1.)
        if 200 <= i < 200 + len(special) * 20:
            case, index = divmod(i - 200, 20)
            at = index * 4 if index < 16 else 80 + (index - 16) * 4
            struct.pack_into("<I", arena, start + at, special[case])
        test.check(arena, SPECS[0][1], bounds, vertices, count, height)
        before = arena.raw
        for name, original, faithful, parameter in pairs:
            call(original, bounds, vertices, count, parameter, out)
            expected = arena.raw
            arena.raw = before
            call(faithful, bounds, vertices, count, parameter, out)
            if arena.raw != expected:
                raise AssertionError(f"{name} case {i}, count {count}, input {before.hex()}")
            arena.raw = before
    return test.calls * 3


def check_boundary(lib, image):
    # A triangle with a subnormal endpoint distinguishes FTZ from DAZ.
    lib.winding_boundary.argtypes = [P, C.c_uint]
    lib.winding_boundary.restype = C.c_int
    va = 0xa3cc0
    entry = lib.math_entry(va)
    if not entry:
        raise AssertionError("missing winding mask")
    regions = [(0x16122e0, 0x1612300), (0x1ac6320, 0x1ac6330)]
    saved = [bytes(image[a:b]) for a, b in regions]
    try:
        image[0x16122e0:0x1612300] = struct.pack("<4I4f", 0xffffffff, 0xffffffff, 0xffffffff, 0, 1., 1., 1., 1.)
        image[0x1ac6320:0x1ac6330] = struct.pack("<4f", *([1.e-5] * 4))
        results = set()
        for mode in (0, 0x40, 0x8000, 0x8040):
            want = lib.winding_boundary(image.addr + va, mode)
            results.add(want)
            if lib.winding_boundary(entry, mode) != want:
                raise AssertionError(f"winding boundary differs under MXCSR mode {mode:#x}")
        if len(results) < 2:
            raise AssertionError("boundary fixture did not distinguish denormal modes")
    finally:
        for (a, b), data in zip(regions, saved):
            image[a:b] = data


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("polygon_winding_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/polygon_winding.cpp",
                                                             "../tests/replay/math_entry_probe.cpp"])
        regions = [(0x16122e0, 0x1612330), (0x1612400, 0x1612450), (0x1ac62b0, 0x1ac6390)]
        before = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        check_boundary(lib, image)
        if before != [bytes(image[a:b]) for a, b in regions]:
            raise AssertionError("polygon data changed")
        try:
            for va, step in ((0x16122e0, .5), (0x1612310, 1.), (0x1612430, 1.5)):
                image[va:va+16] = struct.pack("<4I", 0xffffffff, 0xffffffff, 0xffffffff, 0)
                image[va+16:va+32] = struct.pack("<4f", step, -.25, 2., .125)
            image[0x1ac6300:0x1ac6310] = struct.pack("<4f", .5, .25, -.25, 0.)
            image[0x1ac6320:0x1ac6330] = struct.pack("<4f", .75, .25, .5, 0.)
            image[0x1ac6330:0x1ac6340] = struct.pack("<4f", 1., 2., 3., 4.)
            calls += compare(lib, image)
        finally:
            for (a, b), data in zip(regions, before):
                image[a:b] = data
        print(f"polygon winding: {calls} calls matched, full memory, masks and overlap")


if __name__ == "__main__":
    main(sys.argv[1])
