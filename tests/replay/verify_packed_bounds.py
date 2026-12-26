"""Compare oriented boxes and packed spheres, including in-place outputs and boundary cases."""
import ctypes as C
import random
import struct
import sys

import replay
from math_replay import MathReplay

P = C.c_void_p
SPECS = [
    ("000a44c0", "make_oriented_box", None, P, P, P),
    ("000a4520", "enclosing_axis_bounds", P, P, P),
    ("000a5e20", "expand_sphere_by_point", None, P, P),
    ("000a6c80", "transform_sphere_max_axis", P, P, P, P),
    ("000a6d60", "transform_sphere_first_axis", P, P, P, P),
    ("000a6e30", "transform_sphere_quaternion", P, P, P, P),
]
SLAB = 0xa4610
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]
FUNCTIONS.append(("ps4-0133", "000a4610", "sphere_box_slab_mask"))


def compare(lib, image):
    test = MathReplay(image, lib, SPECS)
    slab = lib.box_slab_call
    slab.argtypes = [P, P, P, P]
    slab.restype = None
    entry = lib.math_entry(SLAB)
    if not entry:
        raise AssertionError("missing or duplicate slab entry")
    rng = random.Random(0xa4520)
    arena = C.create_string_buffer(352)
    off = (-C.addressof(arena) % 16) + 16
    box = C.addressof(arena) + off
    sphere, point, matrix, out = (box + i for i in (80, 96, 112, 192))
    boundary = (0., -0., 0.99999994, 1., 1.0000001, 2., 2.0000002, -2., -1.)
    special = (0x80000000, 1, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345)
    for i in range(4096):
        arena.raw = rng.randbytes(len(arena))
        if i < len(boundary):
            x = boundary[i]
            axes = [1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1., 0.]
            values = [0., 0., 0., 1., 1., 1., 1., 0., *axes, x, 0., 0., 1.,
                      0., 0., 0., 1., *axes, x, 2., 3., 1.]
            if i == 0:
                values[28:32] = [0.] * 4
        else:
            values = [rng.uniform(-10, 10) for _ in range(44)]
        struct.pack_into("<44f", arena, off, *values)
        if len(boundary) <= i < len(boundary) + 44 * len(special):
            case, index = divmod(i - len(boundary), 44)
            struct.pack_into("<I", arena, off + index * 4, special[case])
        test.check(arena, "make_oriented_box", out, matrix, sphere)
        test.check(arena, "enclosing_axis_bounds", out, box)
        test.check(arena, "expand_sphere_by_point", sphere, point)
        for name in ("transform_sphere_max_axis", "transform_sphere_first_axis", "transform_sphere_quaternion"):
            test.check(arena, name, out, sphere, matrix)
            test.check(arena, name, sphere, sphere, matrix)
        before = arena.raw
        slab(image.addr + SLAB, box, sphere, out)
        expected = arena.raw
        arena.raw = before
        slab(entry, box, sphere, out)
        if arena.raw != expected:
            raise AssertionError(f"sphere_box_slab_mask case {i}, input {before.hex()}")
    return test.calls + i + 1


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("packed_bounds_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/packed_bounds.cpp",
                                                           "../tests/replay/math_entry_probe.cpp"])
        regions = [(0x16124b0, 0x16124f0), (0x1612730, 0x1612750), (0x1612890, 0x1612910),
                   (0x1ac62b0, 0x1ac63d0)]
        before = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        if before != [bytes(image[a:b]) for a, b in regions]:
            raise AssertionError("bounds data changed")
        try:
            rng = random.Random(0xa6c80)
            for va in (0x1612730, 0x1612740, 0x16128d0, 0x16128e0, 0x1ac6340, 0x1ac6350, 0x1ac6380, 0x1ac63c0):
                image[va:va+16] = struct.pack("<4f", *(rng.uniform(-2., 2.) for _ in range(4)))
            for va in (0x16124b0, 0x16124d0, 0x1612890, 0x16128b0, 0x16128f0, 0x1ac62b0):
                image[va:va+16] = struct.pack("<4I", 0, 0xffffffff, 0, 0xffffffff)
                if va != 0x1ac62b0:
                    image[va+16:va+32] = struct.pack("<4f", 1., 0., 1., 0.)
            calls += compare(lib, image)
        finally:
            for (a, b), data in zip(regions, before):
                image[a:b] = data
        print(f"packed bounds: {calls} calls matched, full memory and return values")


if __name__ == "__main__":
    main(sys.argv[1])
