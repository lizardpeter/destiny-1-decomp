"""Packed frame generation and matrix conversion, including coefficient and mask dependence."""
import ctypes as C
import math
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "000903f0", "expand_affine_columns"),
    ("ps4-0133", "000904e0", "reduce_affine_columns"),
    ("ps4-0133", "000905e0", "reduce_affine_columns_alt"),
    ("ps4-0133", "00093a50", "bisector_quaternion"),
    ("ps4-0133", "00094460", "paired_frame_dots"),
    ("ps4-0133", "00097b50", "direction_from_pair"),
    ("ps4-0133", "00097c30", "direction_from_angles"),
    ("ps4-0133", "00098130", "normal_from_direction"),
    ("ps4-0133", "00098230", "frame_from_direction"),
    ("ps4-0133", "00099840", "signed_cross_length"),
]


def cases():
    rng = random.Random(0x98130)
    columns = [1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1., 0., 3., 2., 1., 1.]
    transform = [1., 1., 0., 0., 0., 1., 0., 0., 0., 1., 3., 2., 1.]
    yield struct.pack("<29f", *columns, *transform)
    for x in (0., -0., 1.e-6, 1., -1., math.pi, -math.pi, 1.e9):
        yield struct.pack("<29f", x, 0., 0., 0., -x, 0., 0., 0., *columns[8:], x, *transform[1:])
        yield struct.pack("<29f", 0., 0., x, 1., *columns[4:], x, *transform[1:])
    finite = [rng.uniform(-2, 2) for _ in range(29)]
    for bits in (0x80000000, 1, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345):
        for i in range(29):
            data = bytearray(struct.pack("<29f", *finite))
            struct.pack_into("<I", data, 4 * i, bits)
            yield bytes(data)
    for _ in range(4096):
        yield struct.pack("<29f", *(rng.uniform(-20., 20.) for _ in range(29)))


def compare(lib, image):
    lib.math_entry.argtypes = [C.c_uint64]
    lib.math_entry.restype = C.c_void_p
    call = lib.frame_call
    call.argtypes = [C.c_uint64, C.c_void_p, C.c_void_p, C.c_void_p]
    call.restype = C.c_int
    pairs = []
    for _, va, name in FUNCTIONS:
        entry = int(va, 16)
        address = lib.math_entry(entry)
        if not address:
            raise AssertionError(f"missing or duplicate {name}")
        pairs.append((name, entry, address))
    arena = C.create_string_buffer(192)
    offset = 16 + (-C.addressof(arena) % 16)
    vectors = C.addressof(arena) + offset
    transform = vectors + 84
    for i, data in enumerate(cases(), 1):
        seed = bytearray(b"\xa5" * len(arena))
        seed[offset:offset+64] = data[:64]
        seed[offset+84:offset+136] = data[64:]
        initial = bytes(seed)
        for name, entry, address in pairs:
            arena.raw = initial
            if call(entry, image.addr + entry, vectors, transform):
                raise AssertionError(f"missing probe or source change for {name}")
            expected = arena.raw
            arena.raw = initial
            if call(entry, address, vectors, transform) or arena.raw != expected:
                diff = next((j - offset for j, (a, b) in enumerate(zip(expected, arena.raw)) if a != b), None)
                raise AssertionError(f"{name} case {i}, first differing byte {diff}, input {data.hex()} "
                                     f"expected {expected.hex()} actual {arena.raw.hex()}")
    return i * len(pairs)


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("packed_frames_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/packed_frames.cpp",
                                                           "../tests/replay/math_entry_probe.cpp"])
        regions = [(0x16100b0, 0x1610160), (0x1610900, 0x1610930), (0x1610fd0, 0x1611170),
                   (0x1611290, 0x16112f0), (0x16115f0, 0x1611630), (0x1ac6290, 0x1ac6390)]
        original = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        if original != [bytes(image[a:b]) for a, b in regions]:
            raise AssertionError("frame constants changed")
        rng = random.Random(0x97c30)
        try:
            for a, b in regions:
                for va in range(a, b, 16):
                    image[va:va+16] = struct.pack("<4f", *(rng.uniform(0.01, 1.) for _ in range(4)))
            # A lane selector is either all bits or zero. Arbitrary floating-point bit patterns
            # here can manufacture multiple NaN payloads when mixing two finite vectors.
            for va in (0x1610900, 0x1611080, 0x1611150, 0x16112a0, 0x16112e0, 0x16115f0, 0x1ac6290):
                image[va:va+16] = struct.pack("<4I", 0xffffffff, 0, 0xffffffff, 0)
            calls += compare(lib, image)
        finally:
            for (a, b), data in zip(regions, original):
                image[a:b] = data
        print(f"packed frames: {calls} calls matched, including matrix outputs and vector lanes")


if __name__ == "__main__":
    main(sys.argv[1])
