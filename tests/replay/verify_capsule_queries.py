"""Compare signed point distance and segment intersection masks with the mapped dependency chain."""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "000a4c80", "capsule_signed_distance"),
    ("ps4-0133", "000a4d20", "capsule_segment_mask"),
    ("ps4-0133", "000a5410", "segment_capsule_mask"),
]


def cases(rng):
    # Collinear, same segment traversed in opposite directions.
    yield (0., 0., 0.), (2., 0., 0.), .1, (2., 0., 0.), (-2., 0., 0.)
    for x in (0., -.5, -1., 1., 2., 3., 4.):
        for z in (0., 1.e-8, .99999994, 1., 1.0000001, -1.):
            for direction in ((0., 0., 0.), (2., 0., 0.), (-2., 0., 0.), (0., 2., 0.), (1., 1.e-5, 0.)):
                yield (0., 0., 0.), (2., 0., 0.), 1., (x, -1., z), direction
    for i in range(8192):
        def vector():
            return tuple(rng.uniform(-4., 4.) for _ in range(3))
        start = vector()
        end = start if i % 11 == 0 else vector()
        radius = rng.uniform(-.125, 3.)
        if i % 7 == 0:
            scale = rng.choice((1., -1., .5, 2., 0., 1.e-6))
            direction = tuple((b - a) * scale for a, b in zip(start, end))
        else:
            direction = vector()
        yield start, end, radius, vector(), direction


def compare(lib, image):
    rng = random.Random(0xa4d20)
    lib.math_entry.argtypes = [C.c_uint64]
    lib.math_entry.restype = C.c_void_p
    call = lib.capsule_call
    call.argtypes = [C.c_void_p, C.c_uint, C.c_void_p, C.c_void_p]
    call.restype = None
    entries = []
    for (_, va, name), arity in zip(FUNCTIONS, (2, 3, 5)):
        original = image.addr + int(va, 16)
        faithful = lib.math_entry(int(va, 16))
        if not faithful:
            raise AssertionError(f"missing or duplicate entry for {name}")
        entries.append((name, original, faithful, arity))

    arena = C.create_string_buffer(160)
    start = (-C.addressof(arena) % 16) + 16
    inputs = C.addressof(arena) + start
    out = inputs + 96
    special = (1, 0x80000000, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345)
    for i, (a, b, radius, origin, direction) in enumerate(cases(rng)):
        arena.raw = rng.randbytes(len(arena))
        axis = [y - x for x, y in zip(a, b)]
        struct.pack_into("<24f", arena, start, *a, radius, *b, radius, *origin, 1., *direction, 0.,
                         *axis, 0., radius, radius, radius, radius)
        if 220 <= i < 220 + len(special) * 24:
            case, index = divmod(i - 220, 24)
            struct.pack_into("<I", arena, start + index * 4, special[case])
        before = arena.raw
        for name, original, faithful, arity in entries:
            call(original, arity, inputs, out)
            expected = arena.raw
            arena.raw = before
            call(faithful, arity, inputs, out)
            if arena.raw != expected:
                raise AssertionError(f"{name} case {i}, input {before.hex()}")
            arena.raw = before
    return (i + 1) * len(entries)


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("capsule_queries_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/capsule_queries.cpp",
                                                            "../tests/replay/math_entry_probe.cpp"])
        guard = C.c_uint64(0x1413)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        regions = [(0x1611170, 0x16111b0), (0x1612590, 0x16125b0), (0x1612610, 0x1612670),
                   (0x1ac62b0, 0x1ac6390), (0x1a1f100, 0x1a1f108)]
        before = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        if before != [bytes(image[a:b]) for a, b in regions] or guard.value != 0x1413:
            raise AssertionError("capsule data changed")
        try:
            for va in (0x1612590, 0x1612610):
                image[va:va+16] = struct.pack("<4I", 0xffffffff, 0, 0xffffffff, 0)
                image[va+16:va+32] = struct.pack("<4f", 0., .25, 0., 1.)
            image[0x1ac62b0:0x1ac62c0] = struct.pack("<4I", 0, 0, 0xffffffff, 0xffffffff)
            image[0x1612630:0x1612640] = struct.pack("<4f", 1., .75, .25, 1.25)
            image[0x1612640:0x1612650] = struct.pack("<4f", .125, .25, .5, .75)
            image[0x1612650:0x1612660] = struct.pack("<4f", .25, .375, .75, 1.)
            image[0x1612660:0x1612670] = struct.pack("<4f", -1., -.5, -1., 1.)
            image[0x1ac6320:0x1ac6330] = struct.pack("<4f", .125, .25, .5, 0.)
            calls += compare(lib, image)
        finally:
            for (a, b), data in zip(regions, before):
                image[a:b] = data
        print(f"capsule queries: {calls} calls matched, full memory and packed results")


if __name__ == "__main__":
    main(sys.argv[1])
