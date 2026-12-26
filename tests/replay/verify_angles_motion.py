"""Replay angular cutoffs, signed and unsigned reduction, bounded acceleration and damped motion."""
import ctypes as C
import math
import random
import struct
import sys

import replay
from math_replay import MathReplay

P, F, U = C.c_void_p, C.c_float, C.c_uint8
SPECS = [
    ("000913d0", "angle_separation", F, F, F),
    ("00091420", "signed_angle_delta", F, F, F),
    ("00091470", "wrap_angle_positive", F, F),
    ("00091500", "wrap_angle_signed", F, F),
    ("000a99c0", "wrap_angle_truncated", F, F),
    ("000aa7e0", "approach_with_speed_limit", U, F, F, F, F, F, F, P, P, U),
    ("000aa980", "spring_step_xyz", None, F, F, F, P, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(test):
    rng = random.Random(0x91470)
    arena = C.create_string_buffer(64)
    base = C.addressof(arena)
    pos, vel, target = (base + k for k in (4, 20, 36))
    edges = [0., -0., 1.e-45, -1.e-45, 1.e12, -1.e12, 3.e38, -3.e38, math.nan, math.inf, -math.inf]
    for i in range(1, 9):
        bits, = struct.unpack("<I", struct.pack("<f", math.pi * i))
        for word in range(bits - 1, bits + 2):
            angle, = struct.unpack("<f", struct.pack("<I", word))
            edges.extend([angle, -angle])
    for i in range(8192):
        x, y = rng.uniform(-1.e4, 1.e4), rng.uniform(-1.e4, 1.e4)
        if i < len(edges):
            x, y = edges[i], 0.
        elif i % 2 == 0:
            x, y = rng.uniform(-math.pi, math.pi), rng.uniform(-math.pi, math.pi)
        test.check(arena, "angle_separation", y, x)
        test.check(arena, "signed_angle_delta", y, x)
        test.check(arena, "wrap_angle_positive", x)
        test.check(arena, "wrap_angle_signed", x)
        test.check(arena, "wrap_angle_truncated", x)
        arena.raw = rng.randbytes(len(arena))
        for offset in (4, 20, 36):
            struct.pack_into("<3f", arena, offset, *(rng.uniform(-8, 8) for _ in range(3)))
        dt = rng.choice((0., -0.01, 1 / 60., rng.uniform(0., 2.)))
        accel, speed_limit = rng.uniform(0., 12.), rng.uniform(0., 5.)
        goal = x if i < len(edges) else rng.uniform(-4, 4)
        for wrap in (0, 1):
            test.check(arena, "approach_with_speed_limit", goal, dt, accel, speed_limit, -4., 4., pos, vel, wrap)
        test.check(arena, "spring_step_xyz", accel, speed_limit, dt, pos, vel, target)
    # Exact arrival, a half-turn each way, one-tick acceleration, and a wrap crossing.
    for goal in (0., 1., -1., 4., -4., 7., -7.):
        for wrap in (0, 1):
            struct.pack_into("<f", arena, 4, 0.)
            struct.pack_into("<f", arena, 20, 0.)
            test.check(arena, "approach_with_speed_limit", goal, 1., 1., 4., -4., 4., pos, vel, wrap)


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("math_entry_probe.cpp", tmp, ["evil/shared/engine/source/engine/math/angles_motion.cpp"])
        # map_image does not run the initializer at 00090060. Use its exact two writes, then
        # exercise alternate periods to catch an accidental use of literals in the two deltas.
        test = MathReplay(image, lib, SPECS)
        for turn, half in ((0x40c90fdb, 0x40490fdb), (0x43b40000, 0x43340000)):
            image[0x295a874:0x295a878] = struct.pack("<I", turn)
            image[0x295a880:0x295a884] = struct.pack("<I", half)
            globals_before = bytes(image[0x295a870:0x295a890])
            if turn == 0x40c90fdb:
                compare(test)
            else:
                arena = C.create_string_buffer(4)
                for a, b in ((0., 180.), (5., 359.), (100., 0.), (360., 0.)):
                    test.check(arena, "signed_angle_delta", a, b)
                    test.check(arena, "angle_separation", a, b)
            if bytes(image[0x295a870:0x295a890]) != globals_before:
                raise AssertionError("angular constants modified")
        print(f"angles and motion: {test.calls} calls matched, return bits and full state")


if __name__ == "__main__":
    main(sys.argv[1])
