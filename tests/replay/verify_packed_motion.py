"""Packed math: compare all 128 return bits and every by-reference input and output."""
import ctypes as C
import math
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "00092c40", "scaled_triangle_xy"),
    ("ps4-0133", "00099a20", "packed_approach"),
    ("ps4-0133", "00099b30", "packed_limited_spring"),
    ("ps4-0133", "00099bd0", "packed_cubic_samples"),
    ("ps4-0133", "00099db0", "normalize_xyz_to_xy"),
    ("ps4-0133", "00099f80", "normalized_xyz_estimate"),
    ("ps4-0133", "0009a020", "normalize_xyz_masked"),
    ("ps4-0133", "0009a300", "packed_axis_rotation"),
    ("ps4-0133", "0009af50", "packed_wrap_once"),
    ("ps4-0133", "0009afa0", "packed_remap"),
]


def cases():
    rng = random.Random(0x99a20)
    plain = [rng.uniform(-10., 10.) for _ in range(32)]
    for v in ((0., 0., 0., 0.), (0., 0., 0., 9.), (0., 0., 2., 0.), (3., 4., 0., 10.),
              (math.pi, -math.pi, math.tau, -math.tau), (1.e-3, 0., 0., 0.)):
        yield struct.pack("<32f", *v, *plain[4:])
    zero, one = [0.] * 4, [1.] * 4
    for span in (zero, [1., 0., -1., 0.], [1.e-7] * 4):
        yield struct.pack("<32f", *one, *zero, *span, *one, *zero, *one, *zero, *zero)
    # All lanes reach the goal, then a mixture of stopped and still moving.
    for goal in (zero, [0., -1., 0., 2.]):
        yield struct.pack("<32f", *goal, *([0.1] * 4), *one, *one, *([-2.] * 4), *([2.] * 4), *zero, *zero)
    for bits in (0, 0x80000000, 1, 0x80000001, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345):
        for lane in range(32):
            data = bytearray(struct.pack("<32f", *plain))
            struct.pack_into("<I", data, lane * 4, bits)
            yield data
    for i in range(4096):
        values = [rng.uniform(-4., 4.) for _ in range(32)]
        if i % 2:
            values[4:16] = [rng.uniform(0.001, 2.) for _ in range(12)]
            values[16:24] = [-2.] * 4 + [2.] * 4
        yield struct.pack("<32f", *values)


def compare(lib, image):
    lib.math_entry.argtypes = [C.c_uint64]
    lib.math_entry.restype = C.c_void_p
    call = lib.packed_motion_call
    call.argtypes = [C.c_uint64, C.c_void_p, C.c_void_p]
    call.restype = C.c_int
    pairs = {}
    for _, va, name in FUNCTIONS:
        entry = int(va, 16)
        rebuilt = lib.math_entry(entry)
        if not rebuilt:
            raise AssertionError(f"missing or duplicate {name}")
        pairs[name] = entry, image.addr + entry, rebuilt
    for i, data in enumerate(cases(), 1):
        for name, (entry, orig, rebuilt) in pairs.items():
            state = C.create_string_buffer(bytes(data), 144)
            if call(entry, orig, state):
                raise AssertionError(f"missing probe for {name}")
            expected = state.raw
            state.raw = bytes(data) + bytes(16)
            if call(entry, rebuilt, state) or state.raw != expected:
                diff = next((j for j, (a, b) in enumerate(zip(expected, state.raw)) if a != b), None)
                raise AssertionError(f"{name} case {i}, first differing byte {diff}, input {data.hex()} "
                                     f"expected {expected.hex()} actual {state.raw.hex()}")
    return i * len(pairs)


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("packed_motion_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/packed_motion.cpp",
                                                           "../tests/replay/math_entry_probe.cpp"])
        regions = [(0x1611660, 0x1611760), (0x1ac6320, 0x1ac6420)]
        before = [bytes(image[a:b]) for a, b in regions]
        calls = compare(lib, image)
        if before != [bytes(image[a:b]) for a, b in regions]:
            raise AssertionError("coefficient data changed")
        # Vary each data word independently to catch a misplaced read, a scalar broadcast, or a
        # hardcoded guess for a coefficient. The first pass above always uses the unmodified image.
        rng = random.Random(0x9af50)
        try:
            for va in (0x1611660, 0x1611670, 0x1611680, 0x16116b0, 0x16116c0, 0x16116d0,
                       0x16116e0, 0x1611750, 0x1ac6320, 0x1ac6380, 0x1ac63b0, 0x1ac63c0,
                       0x1ac63d0, 0x1ac6400, 0x1ac6410):
                image[va:va+16] = struct.pack("<4f", *(rng.uniform(.01, 2.) for _ in range(4)))
            for va in (0x16116f0, 0x1611740):
                image[va:va+16] = struct.pack("<4I", 0xffffffff, 0, 0x7fffffff, 0xffffffff)
            modified = [bytes(image[a:b]) for a, b in regions]
            calls += compare(lib, image)
            if modified != [bytes(image[a:b]) for a, b in regions]:
                raise AssertionError("modified coefficients changed during replay")
        finally:
            for (a, b), data in zip(regions, before):
                image[a:b] = data
        print(f"packed motion: {calls} calls matched, all lanes and all state")


if __name__ == "__main__":
    main(sys.argv[1])
