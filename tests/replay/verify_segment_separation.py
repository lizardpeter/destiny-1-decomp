"""Check both output parameters and the complete packed distance for two 3D segments."""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "000988b0", "segment_pair_distance_squared")]


def cases(rng):
    origin, axis = (0., 0., 0.), (1., 0., 0.)
    yield origin, axis, (2., -1., 0.), (1., 2., 0.)
    for x in (-2., -1., -.5, -0., .5, 1., 1.0000001, 2.):
        for y in (-1., 0., 1.):
            for dy in (0., .0099999, .01, .0100001, 1., -1.):
                for dx in (0., 1., -1.):
                    yield origin, axis, (x, y, 0.), (dx, dy, 0.)
    for i in range(8192):
        def vector():
            return tuple(rng.uniform(-8., 8.) for _ in range(3))
        da = vector() if i % 8 else origin
        db = vector() if i % 3 else tuple(-v for v in da)
        yield vector(), da, vector(), db


def compare(lib, image):
    lib.math_entry.argtypes = [C.c_uint64]
    lib.math_entry.restype = C.c_void_p
    original, faithful = image.addr + 0x988b0, lib.math_entry(0x988b0)
    if not faithful:
        raise AssertionError("missing or duplicate segment pair entry")
    call = lib.segment_pair_call
    call.argtypes = [C.c_void_p] * 5
    call.restype = None
    rng = random.Random(0x988b0)
    arena = C.create_string_buffer(176)
    offset = (-C.addressof(arena) % 16) + 16
    inputs = C.addressof(arena) + offset
    ta, tb, distance = (inputs + off for off in (64, 80, 96))
    special = (1, 0x80000000, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345)
    for i, (a, da, b, db) in enumerate(cases(rng)):
        arena.raw = rng.randbytes(len(arena))
        struct.pack_into("<16f", arena, offset, *a, 1., *da, 0., *b, 1., *db, 0.)
        if 450 <= i < 450 + 16 * len(special):
            case, index = divmod(i - 450, 16)
            struct.pack_into("<I", arena, offset + 4 * index, special[case])
        before = arena.raw
        for second in (tb, ta):
            call(original, inputs, ta, second, distance)
            expected = arena.raw
            arena.raw = before
            call(faithful, inputs, ta, second, distance)
            if arena.raw != expected:
                pos = next(j for j, pair in enumerate(zip(arena.raw, expected)) if pair[0] != pair[1])
                raise AssertionError(f"segment pair case {i}, differing byte {pos}, input {before.hex()}")
            arena.raw = before
    return (i + 1) * 2


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("segment_separation_probe.cpp", tmp,
                           ["evil/shared/engine/source/engine/math/segment_separation.cpp",
                            "../tests/replay/math_entry_probe.cpp"])
        regions = [(0x1611380, 0x16113c0), (0x1ac6320, 0x1ac63d0)]
        before = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        if before != [bytes(image[a:b]) for a, b in regions]:
            raise AssertionError("segment constants changed")
        try:
            image[0x1611380:0x1611390] = struct.pack("<4f", .5, .75, 1.25, 1.)
            image[0x16113a0:0x16113b0] = struct.pack("<4f", .125, .25, .5, .375)
            image[0x1ac6320:0x1ac6330] = struct.pack("<4f", .25, .125, .5, .375)
            image[0x1ac63c0:0x1ac63d0] = struct.pack("<4f", .5, .25, .75, .625)
            calls += compare(lib, image)
        finally:
            for (a, b), data in zip(regions, before):
                image[a:b] = data
        print(f"segment separation: {calls} calls matched, all memory and distance lanes")


if __name__ == "__main__":
    main(sys.argv[1])
