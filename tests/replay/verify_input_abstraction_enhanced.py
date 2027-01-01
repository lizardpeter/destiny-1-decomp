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



def steps(lib, mem, rng):
    """The steps of the player's controls (control_steps.h, P0240): each has its part of the frame's time and its own input; after it
    the frame's is back, but for what the controls changed."""
    lib.probe_until.restype = C.c_int64
    lib.probe_now.argtypes = [C.c_int64]
    During = C.CFUNCTYPE(None)
    f32 = lambda v: struct.unpack("<f", struct.pack("<f", v))[0]
    R, N = faithful.REGION, faithful.SIZE
    P = R + PLAYER0
    now, before, last, ticked = 1000000, 0, None, True
    checked = 0
    mem[R:R + N] = bytes(N)
    for case in range(3000):
        begun = now = now + rng.randrange(2000, 60000)
        lib.probe_now(now)
        lib.probe_mouse(0, 0.0, 0.0, 2.0, 1.0)
        frame_slots = rng.getrandbits(21)
        lib.probe_bound(frame_slots, 1.0, 0.0, 1)
        lib.probe_reads()
        lib.recon_enhanced()
        skipped = lib.probe_reads()
        if last is None:
            # no controls since the last frame: that frame's input is read all the same, for nobody
            assert skipped == 1 and lib.probe_until() == before, (case, skipped, lib.probe_until(), before)
            start, ticked = before, True
        else:
            assert skipped == 0, (case, skipped)
            start = last
        before = begun
        if rng.random() < 0.15:  # a menu
            last = None
            continue
        count = rng.choice((1, 1, 2, 3, 5))
        for number in range(count):
            now += rng.randrange(0, 3000)
            lib.probe_now(now)
            slots, left = rng.getrandbits(21), rng.choice((-1.0, 0.0, 1.0))
            yaw, pitch = rng.uniform(-0.2, 0.2), rng.uniform(-0.2, 0.2)
            lib.probe_bound(slots, 0.0, left, 1)
            lib.probe_mouse(1, yaw, pitch, 2.0, 1.0)
            kept = bytes(mem[P:P + 0x300])
            flag = rng.randrange(21)

            def during():
                s = bytes(mem[P:P + 0x300])
                down = sum((struct.unpack_from("<f", s, k * 0x14 + 8)[0] == 1.0) << k for k in range(21))
                a = struct.unpack_from("<8f", s, 0x2c0)
                seen.append((down, a[1], a[2], a[4]))
                mem[P + flag * 0x14 + 0x11] = 7  # (a byte the controls change)
                struct.pack_into("<f", mem.view, P + 0x2c0, 0.25)

            seen = []
            ticks = count > 1 or rng.random() < 0.6
            lib.probe_step(number, count, int(ticks), During(during))
            assert seen == [(slots, left, f32(f32(yaw) / 2.0), f32(pitch))], (case, seen)
            until = now if number + 1 == count else start + (begun - start) * (number + 1) // count
            assert lib.probe_until() == until and bool(lib.probe_begins()) == ticked, (case, number, count, lib.probe_until(), until)
            ticked = ticks
            want = bytearray(kept)
            want[flag * 0x14 + 0x11] = 7
            assert bytes(mem[P:P + 0x300]) == bytes(want), (case, "the frame's input isn't back")
            checked += 1
        last = until
    print(f"the controls' steps: {checked}, each with its own input and time", flush=True)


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
                assert (axes[2], axes[4], axes[6]) == (0.0, 0.0, 0.0), (case, axes)  # (the controls' steps have the look)
            steps(lib, mem, rng)
            print(f"enhanced input_abstraction_update: {CASES} cases (no input identical to the original; "
                  f"bound input sets exactly the bound buttons and axes)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
