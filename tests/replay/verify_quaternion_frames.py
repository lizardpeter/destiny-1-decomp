"""Quaternion rotations from vectors and basis columns, including the two cross-call paths."""
import ctypes as C
import itertools
import math
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "00093630", "quaternion_from_directions"),
    ("ps4-0133", "00093830", "quaternion_from_bisector"),
    ("ps4-0133", "00093b20", "quaternion_twist_about_axis"),
    ("ps4-0133", "00095770", "quaternion_from_columns"),
    ("ps4-0133", "00095990", "quaternion_from_frame_axes"),
]


def cases(rng):
    h = math.sqrt(.5)
    x, y, z = (1., 0., 0., 0.), (0., 1., 0., 0.), (0., 0., 1., 0.)
    yield x, y, z
    yield (.5, .5, h, 0.), (-.5, -.5, -h, 0.), z
    for basis in itertools.permutations((x, y, z)):
        for signs in itertools.product((-1., 1.), repeat=3):
            yield [tuple(sign * e for e in v) for sign, v in zip(signs, basis)]
    for component in (-1., -.99999994, -.9999, -.9998, 0., .99999994, 1.):
        yield x, (component, math.sqrt(1. - component ** 2), 0., 0.), y
    for a in (x, y, z, (h, h, 0., 0.), (.6, 0., .8, 0.), (0., 0., 0., 0.)):
        for ref in (x, y, z, a):
            yield a, a, ref
            yield a, tuple(-v for v in a), ref
    for i in range(8192):
        def vector():
            return [rng.uniform(-2., 2.) for _ in range(4)]
        def unit():
            v = vector()[:3]
            norm = math.sqrt(sum(j * j for j in v))
            return [*(j / norm for j in v), 0.]
        if i % 4 == 0:
            a = unit()
            yield a, [-v for v in a], unit()
        elif i % 4 == 1:
            yield unit(), unit(), unit()
        else:
            yield vector(), vector(), vector()


def compare(lib, image):
    lib.math_entry.argtypes = [C.c_uint64]
    lib.math_entry.restype = C.c_void_p
    call = lib.quaternion_frame_call
    call.argtypes = [C.c_void_p, C.c_int, C.c_void_p, C.c_void_p]
    call.restype = None
    entries = []
    for (_, va, name), arity in zip(FUNCTIONS, (2, 3, 2, 1, 2)):
        entry = lib.math_entry(int(va, 16))
        if not entry:
            raise AssertionError(f"missing or duplicate entry for {name}")
        entries.append((name, image.addr + int(va, 16), entry, arity))
    rng = random.Random(0x95770)
    arena = C.create_string_buffer(128)
    start = (-C.addressof(arena) % 16) + 16
    vectors = C.addressof(arena) + start
    out = vectors + 64
    special = (1, 0x80000000, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345)
    for i, (a, b, c) in enumerate(cases(rng)):
        arena.raw = rng.randbytes(len(arena))
        struct.pack_into("<12f", arena, start, *a, *b, *c)
        if 120 <= i < 120 + len(special) * 12:
            case, index = divmod(i - 120, 12)
            struct.pack_into("<I", arena, start + index * 4, special[case])
        before = arena.raw
        for name, original, faithful, arity in entries:
            call(original, arity, vectors, out)
            expected = arena.raw
            arena.raw = before
            call(faithful, arity, vectors, out)
            if arena.raw != expected:
                actual = arena.raw[start+64:start+80].hex()
                wanted = expected[start+64:start+80].hex()
                raise AssertionError(f"{name} case {i}: {actual} != {wanted}, input {before.hex()}")
            arena.raw = before
    return (i + 1) * len(entries)


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("quaternion_frames_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/quaternion_frames.cpp",
                                                              "../tests/replay/math_entry_probe.cpp"])
        guard = C.c_uint64(0x95770)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        regions = [(0x16108b0, 0x1610970), (0x1610d30, 0x1610d7c), (0x1ac6280, 0x1ac63e0),
                   (0x1a1f100, 0x1a1f108)]
        before = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        if before != [bytes(image[a:b]) for a, b in regions] or guard.value != 0x95770:
            raise AssertionError("quaternion data changed")
        try:
            for va in (0x16108d0, 0x1610930, 0x1610d40, 0x1ac63b0, 0x1ac63c0):
                image[va:va+16] = struct.pack("<4f", .375, .5, .25, .625)
            image[0x1610d70:0x1610d7c] = struct.pack("<3f", .5, 1.25, .375)
            image[0x1610940:0x1610950] = struct.pack("<4f", 1., 0., 0., 0.)
            image[0x1ac6320:0x1ac6330] = struct.pack("<4f", .1, .25, .5, .125)
            image[0x16108e0:0x16108f0] = struct.pack("<4I", 0xffffffff, 0xffffffff, 0, 0)
            calls += compare(lib, image)
        finally:
            for (a, b), data in zip(regions, before):
                image[a:b] = data
        print(f"quaternion frames: {calls} calls matched, full memory and all packed lanes")


if __name__ == "__main__":
    main(sys.argv[1])
