"""Check the 52-byte affine result, unaligned loads and in-place point/direction masks."""
import ctypes as C
import random
import struct
import sys

import replay
from math_replay import MathReplay

P = C.c_void_p
SPECS = [
    ("00090770", "unpack_quaternion_transform", None, P, P),
    ("000909f0", "packed_as_point", P, P),
    ("00090a10", "packed_as_direction", P, P),
]
LOADS = [("00090720", "load_packed_point"), ("00090ad0", "load_packed_xy")]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS + LOADS]


def compare(lib, image):
    test = MathReplay(image, lib, SPECS)
    load = lib.packed_load_call
    load.argtypes = [P, P, P]
    load.restype = None
    entries = []
    for va, name in LOADS:
        entry = lib.math_entry(int(va, 16))
        if not entry:
            raise AssertionError(f"missing or duplicate entry for {name}")
        entries.append((name, image.addr + int(va, 16), entry))
    rng = random.Random(0x90770)
    arena = C.create_string_buffer(160)
    offset = (-C.addressof(arena) % 16) + 16
    data = C.addressof(arena) + offset
    out = data + 48
    quaternions = [(0., 0., 0., 1.), (0., 0., 0., 0.), (1., 0., 0., 0.), (.5, .5, .5, .5),
                   (.009999, 0., 0., 0.), (.01, 0., 0., 0.), (.010001, 0., 0., 0.)]
    scales = (0., -0., -1., 1., 1.00001, 1.0001, 1.001, 2.)
    special = (1, 0x80000000, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345)
    for i in range(4096):
        arena.raw = rng.randbytes(len(arena))
        if i < len(scales) * len(quaternions):
            q, s = divmod(i, len(scales))
            values = [*quaternions[q], 1., 2., 3., scales[s]]
        else:
            values = [rng.uniform(-5., 5.) for _ in range(8)]
        struct.pack_into("<8f", arena, offset, *values)
        if 60 <= i < 60 + 8 * len(special):
            case, index = divmod(i - 60, 8)
            struct.pack_into("<I", arena, offset + index * 4, special[case])
        test.check(arena, "unpack_quaternion_transform", data, out)
        test.check(arena, "unpack_quaternion_transform", data, out + 4)
        test.check(arena, "packed_as_point", data)
        test.check(arena, "packed_as_direction", data)
        before = arena.raw
        for name, original, faithful in entries:
            src = data + 4 * (i % 4)
            load(original, src, out)
            expected = arena.raw
            arena.raw = before
            load(faithful, src, out)
            if arena.raw != expected:
                raise AssertionError(f"{name} case {i}, input {before.hex()}")
            arena.raw = before
    return test.calls + (i + 1) * len(entries)


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("packed_conversion_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/packed_conversion.cpp",
                                                             "../tests/replay/math_entry_probe.cpp"])
        regions = [(0x1610190, 0x16102b0), (0x1ac6290, 0x1ac63e0)]
        before = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        if before != [bytes(image[a:b]) for a, b in regions]:
            raise AssertionError("conversion data changed")
        try:
            for va in (0x1610190, 0x1610280, 0x16102a0):
                image[va:va+16] = struct.pack("<4I", 0, 0xffffffff, 0, 0xffffffff)
            for va in (0x16101a0, 0x1610290):
                image[va:va+16] = struct.pack("<4f", 1., 0., 1., 0.)
            for va in (0x1610210, 0x1610220, 0x1610240, 0x1610270, 0x1ac63d0):
                image[va:va+16] = struct.pack("<4f", .125, .5, .25, .625)
            calls += compare(lib, image)
        finally:
            for (a, b), data in zip(regions, before):
                image[a:b] = data
        print(f"packed conversions: {calls} matched, including unaligned data and every affine field")


if __name__ == "__main__":
    main(sys.argv[1])
