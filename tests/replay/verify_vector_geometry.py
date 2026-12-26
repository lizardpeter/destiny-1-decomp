"""Check packed and scalar return bits and unchanged inputs of the vector math helpers."""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00092c00", "within_radii_xyz"),
             ("ps4-0133", "00098840", "point_line_distance_squared_xyz"),
             ("ps4-0133", "000999f0", "approach_components"),
             ("ps4-0133", "000a8670", "dot_xy"),
             ("ps4-0133", "000a8690", "determinant_xy"),
             ("ps4-0133", "000a9a10", "length_squared_xy"),
             ("ps4-0133", "000aa520", "length_xy")]


def cases():
    zero = [0.0] * 4
    one = [1.0] * 4
    # 3-4-5 triangle: equality, sign, unequal thresholds, a fourth coordinate to ignore.
    yield struct.pack("<16f", *zero, 3, 4, 0, 100, 4, 5, -5, 6, *one)
    # Non-unit direction, then a zero direction. The last lane matters to approach_components.
    yield struct.pack("<16f", 3, 4, 5, -7, *zero, 0, 2, 0, 9, 1, -1, 0, 1)
    yield struct.pack("<16f", *one, *one, *zero, *zero)
    # Perturb one lane at a time with signed zeros, subnormals, extremes, infinities and NaNs.
    for bits in (0, 0x80000000, 1, 0x80000001, 0x7f7fffff, 0xff7fffff,
                 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345):
        for index in range(16):
            data = bytearray(struct.pack("<16f", *range(-8, 8)))
            struct.pack_into("<I", data, 4 * index, bits)
            yield bytes(data)
    rng = random.Random(0x92c00)
    for _ in range(4096):
        yield struct.pack("<16f", *(rng.uniform(-50, 50) for _ in range(16)))
        yield struct.pack("<16f", *(rng.uniform(-1, 1) * 2.0**rng.randrange(-120, 120)
                                   for _ in range(16)))


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot):
        lib = replay.build("vector_geometry_probe.cpp", tmp,
                           ["evil/shared/engine/source/engine/math/vector_geometry.cpp"])
        run = lib.probe_geometry
        run.argtypes = [C.c_uint64, C.c_bool, C.c_void_p, C.c_void_p]
        run.restype = C.c_int
        original, rebuilt = C.create_string_buffer(16), C.create_string_buffer(16)
        for i, data in enumerate(cases(), 1):
            for _, va, name in FUNCTIONS:
                for side, out in ((True, original), (False, rebuilt)):
                    if run(int(va, 16), side, data, out):
                        raise AssertionError(f"{name} case {i} original={side}: missing function or input changed")
                width = 4 if va in ("000a8670", "000a8690", "000a9a10", "000aa520") else 16
                if original[:width] != rebuilt[:width]:
                    raise AssertionError(f"{name} case {i}: {data.hex()} -> "
                                         f"{original[:width].hex()} != {rebuilt[:width].hex()}")
        print(f"vector geometry: {i} cases per function, all results and inputs identical")


if __name__ == "__main__":
    main(sys.argv[1])
