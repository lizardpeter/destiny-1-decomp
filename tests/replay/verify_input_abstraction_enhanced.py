"""The enhanced input_abstraction_update (P0019, enhanced/.../input_abstraction.cpp) against the original
(native replay, replay.py), with the faithful test's callee recorders.

- With no keyboard or mouse input (nothing bound in use, and the original's keyboard readers reporting
  nothing), every byte of the input abstraction must be what the original leaves.
- With bound input (random abstract buttons, move axes), player 0's buttons
  must be down exactly where bound (analog 1, down frames non-zero), axes 0 and 1 the move axes, the per-frame
  look mode set, and players 1-3 exactly as the original leaves them.
- Mouse look (P0020, with or without bound input): the per-frame look deltas (axes 2 and 4, axis 6 a copy of 4)
  are the radians divided by the turn speeds 00928590 reports.
"""
import ctypes as C
import math
import random
import struct
import sys

import replay
import verify_input_abstraction as faithful

FUNCTIONS = []  # P0019: tested here, recorded in records/patches.tsv
CASES = 3000
PLAYER0 = 0x0273efe0 - faithful.REGION


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("input_abstraction_enhanced_probe.cpp", tmp,
                           ["evil/shared/engine/source/engine/input/input_abstraction.cpp",
                            "../enhanced/evil/shared/engine/source/engine/input/input_abstraction.cpp"])
        lib.probe_hook.restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_bound.argtypes = [C.c_uint32, C.c_float, C.c_float, C.c_int]
        lib.probe_mouse.argtypes = [C.c_int, C.c_float, C.c_float, C.c_float, C.c_float]
        lib.probe_turn_speeds.restype = C.c_uint64
        with replay.map_image(eboot) as mem:
            orig = mem.function(0x926910, None)
            for i, va in enumerate(faithful.HOOKS):
                faithful.hook(mem, va, lib.probe_hook(i))
            for i, slot in enumerate(faithful.SLOTS):
                struct.pack_into("<Q", mem.view, slot, lib.probe_hook(len(faithful.HOOKS) + i))
            faithful.hook(mem, 0x928590, lib.probe_turn_speeds())
            lib.probe_keys_off(1)
            rng = random.Random(4)
            R, N = faithful.REGION, faithful.SIZE
            for case in range(CASES):
                g = bytearray(N) if rng.random() < 0.5 else bytearray(rng.getrandbits(8) for _ in range(N))
                for off in (0x98, 0x98 + 0xa8, 0x98 + 0x150, 0x98 + 0x1f8):
                    struct.pack_into("<h", g, off, rng.randrange(5))
                g[0xea9] = rng.choice((0, 1))
                seed = rng.getrandbits(64)
                bound = rng.random() < 0.5
                slots = rng.getrandbits(21) if bound else 0
                fwd, left = (rng.choice((-1.0, 0.0, 1.0)), rng.choice((-1.0, 0.0, 1.0))) if bound else (0.0, 0.0)
                mouse = rng.random() < 0.4
                yaw, pitch = (rng.uniform(-0.2, 0.2), rng.uniform(-0.2, 0.2)) if mouse else (0.0, 0.0)
                speeds = rng.choice(((2.0943952, 1.0471976), (rng.uniform(0.5, 6), rng.uniform(0.5, 6))))
                out = []
                for side in (orig, lib.recon_enhanced):
                    mem[R:R + N] = bytes(g)
                    lib.probe_case(seed)
                    lib.probe_bound(slots, fwd, left, int(bound))
                    lib.probe_mouse(int(mouse), yaw, pitch, *speeds)
                    side()
                    out.append(bytes(mem[R:R + N]))
                if not bound and not mouse:
                    assert out[0] == out[1], (case, "no input differs", [hex(R + i) for i in range(N) if out[0][i] != out[1][i]][:8])
                    continue
                o, e = out
                assert o[PLAYER0 + 0x300:] == e[PLAYER0 + 0x300:], (case, "players 1-3 differ")
                want = slots
                for k in range(21):
                    b = PLAYER0 + k * 0x14
                    analog, = struct.unpack_from("<f", e, b + 8)
                    on = bool(want >> k & 1)
                    assert analog == (1.0 if on else 0.0) and (e[b + 2] != 0) == on, (case, k, on, analog, e[b + 2])
                axes = struct.unpack_from("<8f", e, PLAYER0 + 0x2c0)
                # two keys go no further than a stick: to the edge of its circle (P0239)
                most = 1 / max(1.0, math.hypot(fwd, left))
                assert all(math.isclose(x, w * most, rel_tol=1e-6) for x, w in zip(axes, (fwd, left))) and e[PLAYER0 + 0x2a0] == 1, (case, axes[:2])
                f32 = lambda v: struct.unpack("<f", struct.pack("<f", v))[0]
                want_look = (f32(f32(yaw) / f32(speeds[0])), f32(f32(pitch) / f32(speeds[1]))) if mouse else (0.0, 0.0)
                assert (axes[2], axes[4], axes[6]) == (want_look[0], want_look[1], want_look[1]), (case, axes, want_look)
            print(f"enhanced input_abstraction_update: {CASES} cases (no input identical to the original; "
                  f"bound input sets exactly the bound buttons and axes, mouse look the per-frame look deltas)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
