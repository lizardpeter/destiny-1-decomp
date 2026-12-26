"""Check line and segment queries, including parallel lines, degeneracy, null and aliased outputs."""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "000925d0", "nearest_segment_xy"),
    ("ps4-0133", "000926f0", "line_parameters_xy"),
    ("ps4-0133", "00092810", "line_distance_xy"),
    ("ps4-0133", "000928b0", "segment_distance_xy"),
    ("ps4-0133", "000929d0", "segment_distance_squared_xy"),
    ("ps4-0133", "00092b00", "segment_radius_mask_xy"),
    ("ps4-0133", "00092c80", "endpoint_parameters_xy"),
    ("ps4-0133", "00097d10", "segment_distance_xyz"),
    ("ps4-0133", "00097e20", "segment_distance_squared_xyz"),
    ("ps4-0133", "00097f30", "nearest_segment_xyz"),
    ("ps4-0133", "00098020", "segment_distance_squared_xyzw"),
]


def cases():
    rng = random.Random(0x925d0)
    zero = (0.,) * 4
    x, y = (1., 0., 0., 0.), (0., 1., 0., 0.)
    for direction in (zero, x, y, (1.e-8, 0., 0., 0.), (0., 0., 4., 0.), (0., 0., 0., 4.)):
        for point in (zero, x, y, (-2., 0., 0., 0.), (0.25, 1., 2., -1.), (3., 0., 0., 0.)):
            yield struct.pack("<16f", *point, *zero, *direction, 0., 0.5, 1., -1.)
    for direction in (x, y, zero, (-1., 0., 0., 0.), (1., 0.00001, 0., 0.)):
        yield struct.pack("<16f", *zero, *x, *y, *direction)
    plain = [rng.uniform(-4., 4.) for _ in range(16)]
    for bits in (0x80000000, 1, 0x80000001, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345):
        for i in range(16):
            data = bytearray(struct.pack("<16f", *plain))
            struct.pack_into("<I", data, 4 * i, bits)
            yield bytes(data)
    for i in range(4096):
        scale = 2.0 ** rng.randrange(-18, 24)
        values = [rng.uniform(-scale, scale) for _ in range(16)]
        if i % 3 == 0:
            values[2::4] = values[3::4] = [0.] * 4
        yield struct.pack("<16f", *values)


def compare(lib, image):
    lib.math_entry.argtypes = [C.c_uint64]
    lib.math_entry.restype = C.c_void_p
    run = lib.projection_call
    run.argtypes = [C.c_uint64, C.c_void_p, C.c_void_p, C.c_int]
    run.restype = C.c_int
    pairs = []
    for _, va, name in FUNCTIONS:
        entry = int(va, 16)
        address = lib.math_entry(entry)
        if not address:
            raise AssertionError(f"missing or duplicate {name}")
        pairs.append((name, entry, address, 0))
        if entry == 0x98020:
            pairs.append((name, entry, address, 1))
        if entry in (0x925d0, 0x97e20, 0x97f30, 0x98020):
            pairs.append((name, entry, address, 2))

    arena = C.create_string_buffer(160)
    offset = 16 + (-C.addressof(arena) % 16)
    vectors = C.addressof(arena) + offset
    for i, data in enumerate(cases(), 1):
        initial = b"\xa5" * offset + data + b"\x5a" * (len(arena) - offset - len(data))
        for name, entry, address, variant in pairs:
            arena.raw = initial
            if run(entry, image.addr + entry, vectors, variant):
                raise AssertionError(f"missing probe for {name}")
            expected = arena.raw
            arena.raw = initial
            if run(entry, address, vectors, variant) or arena.raw != expected:
                diff = next((j - offset for j, (a, b) in enumerate(zip(expected, arena.raw)) if a != b), None)
                raise AssertionError(f"{name} variant {variant} case {i}, first differing byte {diff}, "
                                     f"input {data.hex()} expected {expected.hex()} got {arena.raw.hex()}")
    return len(pairs) * i


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("packed_projection_probe.cpp", tmp,
                           ["evil/shared/engine/source/engine/math/packed_projection.cpp",
                            "../tests/replay/math_entry_probe.cpp"])
        regions = [(0x1610590, 0x16106f0), (0x1611170, 0x1611260), (0x1ac6280, 0x1ac6390)]
        original = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        if original != [bytes(image[a:b]) for a, b in regions]:
            raise AssertionError("geometry coefficients changed")
        # Vary the coefficients independently, including the comparison thresholds.
        rng = random.Random(0x97f30)
        try:
            for va in (*range(0x1610590, 0x1610660, 16), 0x16106e0,
                       *range(0x1611170, 0x1611260, 16), 0x1ac6320, 0x1ac6380):
                image[va:va+16] = struct.pack("<4f", *(rng.uniform(0.01, 1.) for _ in range(4)))
            for va in (0x16111a0, 0x16111e0, 0x1611220, 0x1ac6280):
                image[va:va+16] = struct.pack("<4I", 0xffffffff, 0x7fffffff, 0xffffffff, 0)
            calls += compare(lib, image)
        finally:
            for (a, b), data in zip(regions, original):
                image[a:b] = data
        print(f"packed projection: {calls} calls matched, including all input, output and return lanes")


if __name__ == "__main__":
    main(sys.argv[1])
